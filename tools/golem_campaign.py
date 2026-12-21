"""Local dual-disc campaign. Keep Xbox story scripts and add PS3 core rewards."""
import hashlib
import struct
import zlib
from collections import defaultdict
from ps3_tables import check, entries, rebuild, rows, u32

# map, event, core, PS3 party
BATTLES = (
    ("m25_01_00",8000,7480,83177), ("m27_03_00",8000,7210,83163),
    ("m28_00_00",8000,7410,83173), ("m40_00_00",8000,7280,83168),
    ("m40_02_00",8000,7460,83176), ("m61_02_00",8020,7250,83166),
    ("m63_02_00",8000,7340,83171), ("m68_01_00",8000,7240,83165),
    ("m80_02_00",8010,7490,83178), ("m81_03_00",8000,7320,83170),
    ("m83_02_00",8000,7440,83175), ("m83_10_00",8030,7300,83169),
    ("m83_10_00",8040,7420,83174), ("m83_12_00",8010,7350,83172),
    ("m86_00_00",8000,7230,83164), ("m86_00_00",8010,7270,83167))
CHESTS = {"m25_01_00":7220, "m45_02_00":7470}
REWARDS = {"m83_13_00":7200,"m83_07_00":7490,"m83_09_00":7340}
# Some PS3 maps lack a usable actor record. Reuse only the template's
# behavior, never the position or rotation from the template map.
TEMPLATE_ALLOWED = {7480, 7340, 7490, 7300, 7420, 7350}

# (map, core) -> world X, floor Y, world Z, yaw in degrees.
# Actor forward is local -Z. The two mirrored rooms open towards each other.
FIELD_POSES = {
    ("m25_01_00", 7480): (-1578.0792, 100.47461, -623.35138, 210.66),
    ("m40_00_00", 7280): (6248.7, -519., -3492.2, 60.),  # Clear of o1701_2107
    ("m63_02_00", 7340): (1210., -45.6, -151., 180.),
    ("m80_02_00", 7490): (453.2, 171.8, 2324.5, 150.),
    ("m83_10_00", 7300): (-17725., -3300., 23220., 73.),
    ("m83_10_00", 7420): (-23325., -3300., 22730., 253.),
    ("m83_12_00", 7350): (-24535., -3850., 20150., 165.),
    ("m86_00_00", 7270): (4544., 406.3, -10290., 92.),
}


def put(buf, offset, value):
    struct.pack_into(">I",buf,offset,value)


def party_rows(data):
    count = u32(data,12)
    offsets = [u32(data,32+8*i) for i in range(count)]+[u32(data,20)]
    check(offsets[0]==28+8*count and offsets==sorted(offsets),"Bad party index")
    return {u32(data,28+8*i):(a,data[a:b]) for i,(a,b) in enumerate(zip(offsets,offsets[1:]))}


def formations(base, donor, units):
    original = party_rows(base)
    extra = party_rows(donor)
    keys = range(83162,83179)
    check(not original.keys() & set(keys),"Party ID collision")
    index = bytearray(base[:28])
    put(index,12,len(original)+len(keys))
    start = 28+8*(len(original)+len(keys))
    payload = bytearray()
    layouts = bytearray(base[u32(base,20):u32(base,24)])
    slots = bytearray(base[u32(base,24):])
    for key in [*original,*keys]:
        offset, raw = original[key] if key in original else extra[key]
        row = bytearray(raw)
        at = start+len(payload)
        index.extend(struct.pack(">II",key,at))
        for field in (4,8,16,20):
            ptr = u32(row,field)
            if ptr:
                check(offset<=ptr<=offset+len(raw),"Party pointer outside row")
                put(row,field,ptr-offset+at)
        if key in keys:
            check(all(u32(raw,40+i*8) in units for i in range(u32(raw,12))),"Unknown enemy")
            put(row,36,len(layouts)//12)
            for i in range(u32(raw,32)):
                pos = u32(donor,20)+12*(u32(raw,36)+i)
                layout = bytearray(donor[pos:pos+12])
                src = u32(donor,24)+4*u32(layout,8)
                size = u32(layout,0)*4
                check(src+size<=len(donor),"Missing formation slots")
                put(layout,8,len(slots)//4)
                layouts.extend(layout)
                slots.extend(donor[src:src+size])
        payload.extend(row)
    put(index,20,start+len(payload))
    put(index,24,start+len(payload)+len(layouts))
    out = index+payload+layouts+slots
    check(len(party_rows(out))==len(original)+17,"Missing parties")
    return out

class Reader:
    def __init__(self,data): self.data=data; self.pos=22
    def take(self,n):
        value=self.data[self.pos:self.pos+n]; check(len(value)==n,'Incomplete Lua'); self.pos+=n; return value
    def u8(self): return self.take(1)[0]
    def u32(self): return struct.unpack('<I',self.take(4))[0]
    def string(self):
        n=self.u32(); return self.take(n)[:-1].decode('latin1') if n else None
    def array(self): return [self.u32() for _ in range(self.u32())]
    def proto(self):
        p={'at':self.pos,'source':self.string(),'line':self.u32()}
        p['ups'],p['params'],p['vararg'],p['stack']=[self.u8() for _ in range(4)]
        p['lines']=self.array()
        p['locals']=[(self.string(),self.u32(),self.u32()) for _ in range(self.u32())]
        p['upnames']=[self.string() for _ in range(self.u32())]
        p['k']=[]
        for _ in range(self.u32()):
            t=self.u8()
            if t==0: v=None
            elif t==3: v=struct.unpack('<d',self.take(8))[0]
            elif t==4: v=self.string()
            else: raise ValueError((self.pos,t))
            p['k'].append(v)
        p['p']=[self.proto() for _ in range(self.u32())]
        p['code_at']=self.pos+4
        p['code']=self.array(); p['end']=self.pos
        for i,word in enumerate(p['code'][:-1]):
            if word&63==34:
                child=(word>>6)&0x3ffff
                nextword=p['code'][i+1]
                if nextword&63==7: p['p'][child]['name']=p['k'][(nextword>>6)&0x3ffff]

        return p


def parse(data):
    reader=Reader(data)
    root=reader.proto()
    check(reader.pos==len(data),"Unexpected event trailer")
    return root


def vector(words):
    return struct.pack("<I"+"I"*len(words),len(words),*words)


def constant(k):
    if isinstance(k,str):
        data=k.encode("latin1")+b"\0"
        return struct.pack("<BI",4,len(data))+data
    if k is None:
        return b"\0"
    return struct.pack("<Bd",3,k)


def events(base,donor,encounters):
    # Xbox has the same three-argument reward call under its original name.
    donor=donor.replace(constant("EM_Event_AddItem_AfterBattle"),constant("EM_Event_AddItem"))
    if not base:
        check(len(encounters)==1 and parse(donor)["p"][0]["k"]==[2],"Unrecognized new map script")
        return donor
    x,y=parse(base),parse(donor)
    check(not x["locals"] and not x["upnames"] and x["code"][-1]==32795,"Unsupported event wrapper")
    children=[base[v["at"]:v["end"]] for v in x["p"]]
    count=int(x["p"][0]["k"][0])
    pool=list(x["k"])
    code=x["code"][:-1]
    lines=x["lines"][:-1]
    for idx,key,party in encounters:
        lookup={v.get("name"):v for v in y["p"]}
        check(lookup[f"ON_ACTION_{idx}"]["k"][2]==party and
              lookup[f"ON_CLEAR_{idx+1}"]["k"][3]==key,"Unexpected quest")
        for event in (idx,idx+1):
            check(f"EVENT_ID_{event}" not in pool,"Event collision")
            begin=next(i-1 for i,w in enumerate(y["code"]) if w&63==7 and
                       y["k"][(w>>6)&262143]==f"VERSION_{event}")
            for i in range(begin,begin+30):
                w=y["code"][i]
                op,index=w&63,(w>>6)&262143
                if op==34:
                    v=y["p"][index]
                    check(not v["ups"],"Unexpected closure")
                    value=len(children)
                    children.append(donor[v["at"]:v["end"]])
                else:
                    check(op in (1,7),"Unsupported event declaration")
                    k=y["k"][index]
                    if i==begin+29:
                        check(k.startswith("GET_EVENT_ID_BY_INDEX_"),"Missing event enumeration")
                        k=f"GET_EVENT_ID_BY_INDEX_{count}"
                    if k not in pool:
                        pool.append(k)
                    value=pool.index(k)
                lines.append(y["lines"][i])
                code.append((w&0xff00003f)|(value<<6))
            count+=1
    check(len(children[0])==69 and x["p"][0]["name"]=="GET_EVENT_NUM","Bad event count")
    children[0]=children[0][:41]+struct.pack("<d",count)+children[0][49:]
    prefix=base[:22+4+len(x["source"])+1+8]
    out=(prefix+vector(lines+[x["lines"][-1]])+struct.pack("<III",0,0,len(pool))+
         b"".join(map(constant,pool))+struct.pack("<I",len(children))+b"".join(children)+
         vector(code+[32795]))
    root=parse(out)
    check(root["p"][0]["k"]==[count] and len(root["p"])==len(children),"Broken script")
    check(len({q["name"] for q in root["p"]})-len({q["name"] for q in x["p"]})==len(children)-len(x["p"]),"Duplicate event function")
    return out


def tower(base,donor,core):
    # Preserve Xbox actor references, even where PS3 uses another character.
    def funcs(data):
        return {q["name"]:q for q in parse(data)["p"]}
    out=base
    for name in ("ON_ACTION_0000","ON_WAIT_0002"):
        x,y=funcs(out)[name],funcs(donor)[name]
        raw=donor[y["at"]:y["end"]]
        if name=="ON_WAIT_0002":
            check(y["k"][11]==core,"Missing tower reward")
            raw=raw.replace(constant(y["k"][6]),constant(x["k"][6]))
        out=out[:x["at"]]+raw+out[x["end"]:]
    check(core in funcs(out)["ON_WAIT_0002"]["k"],"Missing core")
    return out

def sections(data):
    pos=0
    result=[]
    while True:
        count=u32(data,pos+8)
        check(0<count<10000 and len(result)<7,"Invalid map index")
        offsets=list(struct.unpack_from(">"+str(count)+"I",data,pos+12))
        end=offsets[-1]
        offsets[-1]=end or len(data)
        check(offsets==sorted(offsets) and offsets[-1]<=len(data),"Invalid map bounds")
        records=[bytearray(data[a:b]) for a,b in zip(offsets,offsets[1:])]
        result.append((data[pos:pos+4],data[u32(data,pos+4):offsets[0]],records))
        if not end:
            return result
        pos=end


def assemble(groups):
    data=bytearray()
    for i,(version,name,records) in enumerate(groups):
        start=len(data)+16+4*len(records)
        data.extend(version+struct.pack(">II",start,len(records)+1))
        offset=start+len(name)
        for v in records:
            data.extend(struct.pack(">I",offset))
            offset+=len(v)
        data.extend(struct.pack(">I",offset if i+1<len(groups) else 0)+name+b"".join(records))
    check(sections(data)==groups,"Map round trip failed")
    return data


def add_tree_entries(tree,first,last):
    # Add new characters at the tree root. Its relative children move together.
    root=tree[0]
    n=u32(root,52)
    check(56+2*n<=len(root),"Invalid spatial index")
    new=root[:56+2*n]+b"".join(struct.pack(">H",i) for i in range(first,last))
    new.extend(bytes(-len(new)%4))
    if len(new)<len(root):
        new.extend(bytes(len(root)-len(new)))
    put(new,52,n+last-first)
    for off in (12,44):
        if u32(root,off):
            put(new,off,u32(root,off)+len(new)-len(root))
    tree[0]=new


def place_guard(actor, name, key):
    if (name, key) not in FIELD_POSES:
        return
    check(u32(actor, 56) == key*100+99 and actor[128:133] == f"c{key}".encode(),
          "Unexpected campaign guard")
    x, y, z, yaw = FIELD_POSES[name, key]
    struct.pack_into(">6f", actor, 20, x, y, z, 0., yaw, 0.)


def mapdata(base,donor,name,encounters,template):
    groups=sections(base)
    models,parts=groups[0][2],groups[3][2]
    source=sections(donor)
    actors=source[3][2]
    first=len(parts)
    def chest(items,number):
        return next(v for v in items if v[128:138]==f"o0200_{number:04}".encode())
    if name in CHESTS:
        x,y=chest(parts,0),chest(actors,0)
        check(u32(x,304)==0xffffffff and u32(y,304)==CHESTS[name],"Unexpected chest")
        x[304:316]=y[304:316]
    def spawn(actor):
        actor=bytearray(actor)
        check(len(actor) in (236,272) and u32(actor,4)==3,"Unexpected actor")
        model=bytearray(source[0][2][u32(actor,12)])
        check(model[20:25]==actor[128:133],"Wrong actor model")
        index=next((j for j,v in enumerate(models) if v[20:25]==model[20:25]),len(models))
        if index==len(models):
            put(model,8,sum(u32(v,4)==3 for v in models))
            put(model,16,0)
            models.append(model)
        m=models[index]
        actor[134:138]=f"{u32(m,16):04}".encode()
        put(m,16,u32(m,16)+1)
        put(actor,8,sum(u32(v,4)==3 for v in parts))
        put(actor,12,index)
        check(all(u32(v,56)!=u32(actor,56) for v in parts),"Duplicate control ID")
        parts.append(actor)
    if encounters and not any(u32(v,56)==990899 for v in parts):
        spawn(next(v for v in actors if u32(v,56)==990899))
    for idx,key,party in encounters:
        actor=next((v for v in actors if u32(v,56)==key*100+99),None)
        if actor is None:
            check(key in TEMPLATE_ALLOWED and (name,key) in FIELD_POSES,"Missing PS3 placement")
            actor=bytearray(template.replace(b"7210",str(key).encode()))
            put(actor,12,next(j for j,v in enumerate(source[0][2]) if v[20:25]==f"c{key}".encode()))
            put(actor,56,key*100+99)
            put(actor,72,idx)
        place_guard(actor, name, key)
        check(u32(actor,72)==idx,"Event mismatch")
        spawn(actor)
    if len(parts)>first:
        for _,_,tree in groups[4:]:
            add_tree_entries(tree,first,len(parts))
    return assemble(groups)


def unpack_map(blob):
    at=32+24*(u32(blob,16)-1)
    start=u32(blob,at+8)
    check(blob[:4]==b"BND3" and start+u32(blob,at+4)==len(blob),"Invalid map archive")
    raw=zlib.decompress(blob[start:])
    check(len(raw)==u32(blob,at+20) and raw[12]==224,"Invalid map payload")
    pos=u32(raw,40)
    return raw[pos:pos+u32(raw,36)],raw,at,start


def repack_map(blob,donor,name,encounters,template):
    base,raw,at,start=unpack_map(blob)
    updated=mapdata(base,donor,name,encounters,template)
    pos=u32(raw,40)
    second=u32(raw,60)
    buf=bytearray(raw[:pos])+updated
    buf.extend(bytes(-len(buf)%2048))
    delta=len(buf)-second
    buf.extend(raw[second:])
    put(buf,36,len(updated))
    for i in range(1,u32(raw,16)):
        field=40+i*20
        put(buf,field,u32(raw,field)+delta)
    compressed=zlib.compress(buf,3)
    result=bytearray(blob[:start])+compressed
    put(result,at+4,len(compressed))
    put(result,at+20,len(buf))
    check(unpack_map(result)[0]==updated,"Map compression failed")
    return result

def campaign(base,changes,stream,directory):
    def donor(path):
        offset,size=directory[path]
        check(size<100*1024*1024,"Unexpected campaign file size")
        stream.seek(offset)
        return stream.read(size)
    def original(path):
        return (base/path).read_bytes()
    # Verify the precise pair before parsing any map offsets or Lua bytecode.
    maps={n for n,*_ in BATTLES}
    paths=({f"event/lua/{n}.out" for n in maps|set(REWARDS)} |
           {f"map/{n}/{n}map.bnd" for n in maps|set(CHESTS)} |
           {"event/flag.dat","battle/partydata.bin"})
    for fetch,digest in (
            (original,"5d6c10db387186c136d16b8ea8ad2bc2b22c7c1f4f08c407e27062b9d17d20bc"),
            (donor,"08e208943abcc69e64c4088bee543366e1bfce490a4b76aa76d3be7aa8d4a88f")):
        checksum=hashlib.sha256()
        for path in sorted(paths):
            if fetch is original and path=="event/lua/m68_01_00.out":
                check(not (base/path).exists(),"Unexpected existing Stream script")
                continue
            checksum.update(fetch(path))
        check(checksum.hexdigest()==digest,"Unsupported campaign revision")
    table="battle/partydata.bin"
    packed="param/parameter.bnd"
    units=rows(changes["battle/unitparam.bin"],208)
    source=donor(table)
    changes[table]=formations(original(table),source,units)
    merged=formations(entries(changes[packed])["partydata.bin"][2],source,units)
    changes[packed]=rebuild(changes[packed],{"partydata.bin":merged})
    flags="event/flag.dat"
    src=donor(flags)
    dest=bytearray(original(flags))
    maps=defaultdict(list)
    for name,idx,key,party in BATTLES:
        maps[name].append((idx,key,party))
        data=donor(f"event/lua/{name}.out")
        clear=next(q for q in parse(data)["p"] if q["name"]==f"ON_CLEAR_{idx+1}")
        flag=int(clear["k"][9])
        row=next(src[j:j+8] for j in range(16,len(src),8) if u32(src,j)==flag)
        check(all(u32(dest,j)!=flag for j in range(16,len(dest),8)),"Duplicate flag")
        dest.extend(row)
    put(dest,0,(len(dest)-16)//8)
    changes[flags]=dest
    for name,core in REWARDS.items():
        path=f"event/lua/{name}.out"
        changes[path]=tower(original(path),donor(path),core)
    template=next(v for v in sections(unpack_map(donor("map/m27_03_00/m27_03_00map.bnd"))[0])[3][2]
                  if u32(v,56)==721099)
    for name in sorted(set(maps)|set(CHESTS)):
        path=f"map/{name}/{name}map.bnd"
        donor_map=unpack_map(donor(path))[0]
        changes[path]=repack_map(original(path),donor_map,name,maps[name],template)
        if maps[name]:
            event=f"event/lua/{name}.out"
            changes[event]=events(None if name=="m68_01_00" else original(event),donor(event),maps[name])

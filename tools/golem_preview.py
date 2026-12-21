"""Create an isolated new-game playtest from a verified dual-disc pack."""
import argparse
from pathlib import Path
import sys
import json
import struct
import shutil
import tempfile
import subprocess

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ps3_content import verified, joliet, CHARACTERS, TABLES, prepare
from ps3_tables import check, entries, rebuild, rows, strings, merge_strings, u32
from golem_models import convert_model, addresses
from array import array
from golem_effects import effects

IDS = tuple(range(7200,7500,10))
PS3 = {
    "text/en/skilllist.txt":"cf1785ba87de338c354cb5aa08b74eb772f2222d5ed012543690f21281b4eb44",
    "menu/facemap.dat":"7d9ecc0c28a23e6997eb4a3bb51af3bdd72a67f660839bfeba7be6746d729561",
    "menu/field.tpf":"80d58aceb4cacece37fab4dc5e90632e1bb33f4e8f81c40c8eb493dc81efbd45",
    "chr/chrprmcnv.cpm":"b205b282c1816640e3fccffc771959508151a7d26def40e57eabaac548839ea1",
    "chr/chrlist.txt":"d8abeadea1f57e6807e6be5b1eeb9420a694348f2841843348d731d25c610f90",
    "param/newgameparam.bin":"13ca9482df4a7a3c48dda2c9674180c9ace026e174fba445bbebfa91468846d6",
    "param/skillrange.bin":"8c761d5a602b410a44066ced845e06e99e1ec190466a7969adee74a4597ea943",
    "text/jp/namelist.txt":"ca9e0857778e9f2ee3d557e418d4054e45646343db88b744750b555c264b9b2b",
    "text/jp/itemlist2.txt":"24df284afbb3f70e1f001b91fb305e7363eba8a0560b8db32871d32c15225f02",
    "text/jp/skilllist.txt":"c3986c2fb1306177c5f9d3776f6e02f9bd2d30d87b0d621df01cb24181d7ae11"
}


def portraits(base, mapping, donor, sheet):
    """Copy only the unused DXT3 blocks occupied by new party portraits."""
    verified(base,"d7ec7b309d3449798b543bc7c8886d66a1c40c31d701104894ef3cb90e7d4734","Xbox menu")
    verified(mapping,"6a2bfacbad5c41dfa4df0a580d0e0c86dfee83b38650e4860f941b53b13c0505","Xbox faces")
    check(sheet[368:374]==b"fe_07\0" and u32(sheet,16)==512 and u32(sheet,20)==1048576,
          "Unexpected PS3 portrait layout")
    check(u32(donor,0)==u32(mapping,0)+len(IDS),"Unexpected portrait count")
    used, extra = set(), set()
    for i in range(u32(donor,0)):
        at = 4+i*16
        key, name, x, y, right, bottom = struct.unpack_from(">II4H",donor,at)
        check(donor[name:]==b"fe_07\0" and right<1024 and bottom<1024,"Invalid portrait")
        blocks = {row*256+col for row in range(y//4,bottom//4+1)
                  for col in range(x//4,right//4+1)}
        if i < u32(mapping,0):
            check(key==u32(mapping,at) and mapping[at+8:at+16]==donor[at+8:at+16],
                  "Original portrait moved")
            used.update(blocks)
        else:
            shared = blocks & used
            check(key == IDS[i-u32(mapping,0)] and
                  (not shared or (key == 7200 and all(b%256 == 173 for b in shared))),
                  "Portrait collision")
            # Chimera shares the leftmost two pixels of its border block with 7050.
            extra.update(blocks - used)
    src = array("H",sheet[512:512+1048576])
    src.byteswap()
    src = src.tobytes()
    out = bytearray(base)
    start = 12+u32(base,4)+65536
    offsets = addresses(256,256,256,4,0,0)
    for i in extra:
        pos = start+offsets[i]
        out[pos:pos+16] = src[16*i:16*i+16]
    return out


def add_roster(base, donor):
    verified(base,"32e95c6d5bcd37fe9fa88ec003ed8c42319f284cb560bc72df36e5d3b927bcd3","Xbox roster")
    old = rows(base,16)
    extra = [v for v in rows(donor,16).values() if u32(v,0)==4 and u32(v,4)-9 in IDS]
    check([u32(v,4) for v in extra]==[i+9 for i in IDS],"Unexpected roster IDs")
    # PS3 removed four earlier rows and reused their keys. Append after the Xbox keys.
    merged = dict(old)
    merged.update({2109+i:v for i,v in enumerate(extra)})
    n = len(merged)
    out = bytearray(base[:48])
    struct.pack_into(">IH",out,0,48+n*16,48+n*8)
    struct.pack_into(">H",out,10,n)
    check(out[6:10] == base[6:10], "Roster type changed")
    for i,key in enumerate(merged):
        out.extend(struct.pack(">II",key,48+n*8+i*16))
    out.extend(b"".join(merged.values()))
    check(rows(out,16)==merged,"Roster verification failed")
    return out


def cpm_records(data):
    offsets = [u32(data,48+i*4) for i in range(u32(data,4))]+[len(data)]
    records = []
    for a,b in zip(offsets,offsets[1:]):
        count = u32(data,a+4)
        check(b-a == 144+36*count and u32(data,a+8)==(a+144 if count else 0),
              "Unrecognized character attachment offsets")
        record = bytearray(data[a:b])
        struct.pack_into(">I",record,8,0)
        records.append(record)
    return records


def character_params(base, donor):
    verified(base,"878ea29722b855fbbd72f735eb4ca11f696a8fc90e4ad2a92bfa31bc43777fc8","Xbox characters")
    records = cpm_records(base)
    extra = [r for r in cpm_records(donor) if u32(r,0) in IDS]
    check([u32(r,0) for r in extra]==list(IDS),"Missing character scales")
    at = next(i for i,r in enumerate(records) if u32(r,0)==8000)
    records[at:at] = extra
    data = bytearray(base[:48])+bytes(4*len(records))
    struct.pack_into(">I",data,4,len(records))
    struct.pack_into(">I",data,12,len(data))
    for i,r in enumerate(records):
        pos = len(data)
        struct.pack_into(">I",data,48+i*4,pos)
        data.extend(r)
        if u32(r,4):
            struct.pack_into(">I",data,pos+8,pos+144)
    check(cpm_records(data)==records,"Character scale verification failed")
    return data


def recruit(data, ids):
    """Insert reserve recruits after Toya and Makoto join. Leave formation untouched."""
    verified(data,"4fe3c03123851808c2877ba2b44412c677718dafb9352b4eb00c7d04c53fef3d","Xbox cafeteria")
    # Lua 5.0 ON_WAIT_0016, no nested functions. Reuse its one-argument JoinChrParty call.
    start, code_at, end = 57305, 58807, 59439
    code = list(struct.unpack_from("<158I",data,code_at))
    lines = list(struct.unpack_from("<158I",data,start+16))
    count_at = start+16+158*4+23
    check(struct.unpack_from("<I",data,count_at)[0]==54,"Unexpected Lua constants")
    more, constants = [], bytearray()
    for i,key in enumerate(ids):
        constants.extend(struct.pack("<Bd",3,key))
        # The festival uses Join(id,1) for a six-slot party. Join(id) uses the
        # 256-slot list instead. Add(id,1) clears the final slot even if absent.
        more.extend([code[134], (2<<24) | ((54+i)<<6) | 1, code[136]])
    for pc,w in enumerate(code):
        if w&63==20 and pc<144 and pc+1+((w>>6)&262143)-131071>=144:
            code[pc] += len(more)<<6
    code[144:144] = more
    lines[144:144] = [lines[130]]*len(more)
    local = bytearray(data[start+16+158*4:count_at])
    struct.pack_into("<I",local,15,155+len(more))
    def vector(words):
        return struct.pack("<I"+"I"*len(words),len(words),*words)
    return (data[:start+12]+vector(lines)+local+struct.pack("<I",54+len(ids))+
            data[count_at+4:code_at-8]+constants+bytes(4)+vector(code)+data[end:])



def cafeteria_reload(data):
    """Dedicated test for a copy of the post-recruitment cafeteria save."""
    verified(data,"4fe3c03123851808c2877ba2b44412c677718dafb9352b4eb00c7d04c53fef3d","Xbox cafeteria")
    # ON_INIT_0000 normally returns 1. Retain its return value and use registers 0/1.
    # Join skips existing members in either list. Never remove or re-form the party.
    start, end = 27113, 27182
    check(struct.unpack_from("<3I",data,end-12)==(1,65563,32795),"Unexpected map init")
    name = b"EM_Event_JoinChrParty\0"
    pool = bytearray(struct.pack("<BdBI",3,1.0,4,len(name))+name)
    words = []
    for i,key in enumerate(IDS):
        pool.extend(struct.pack("<Bd",3,key))
        words.extend([0x45, (1<<24) | ((i+2)<<6) | 1, 0x10059])
    words.extend([1,65563,32795])
    n = len(words)
    return (data[:start+12]+struct.pack("<I",n)+struct.pack("<I",29)*(n-1)+
            struct.pack("<4I",30,0,0,len(IDS)+2)+pool+struct.pack("<II",0,n)+
            struct.pack("<%dI"%n,*words)+data[end:])



def fill_skills(base, donor, ids):
    labels = strings(base,12)
    extra = strings(donor,12)
    data = bytearray(base[:16+12*len(labels)])
    for index,key in enumerate(labels):
        for col,field in enumerate(labels[key]):
            if key in ids and field==bytes(2) and len(extra[key][col])>2:
                field=extra[key][col]
            struct.pack_into(">I",data,20+12*index+4*col,len(data))
            data.extend(field)
    result=strings(data,12)
    check(all(len(result[k][0])>2 for k in ids),"Missing golem skill name")
    return data


def repair_labels(changes,donor):
    init="param/initparam.bnd"
    units=rows(changes["battle/unitparam.bin"],208)
    ids={k for i in IDS for k in struct.unpack_from(">9I",units[i+9],64) if k}
    name="skilllist.txt"
    fixed=fill_skills(entries(changes[init])[name][2],donor["text/en/"+name],ids)
    changes[init]=rebuild(changes[init],{name:fixed})
    changes["text/"+name]=fill_skills(changes["text/"+name],donor["text/jp/"+name],ids)

def build(root, destination, chimera_only=False, cafeteria=None, natural=False):
    settings=json.loads((root/".local/launcher.json").read_text(encoding="utf-8-sig"))
    token=settings["ScenePack"]
    prepare(root,token)
    pack=root/".local/ps3-content"/token
    base=root/".local/game"
    offline=pack/"offline"
    check(not destination.exists(), "Use an empty new test installation")
    changes=game_changes(base,offline,Path(settings["Ps3Iso"]),chimera_only,cafeteria,natural)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        stage=Path(tmp)/"test"
        stage.mkdir()
        for name in ("bin","scripts","tools","launcher",".local/python"):
            shutil.copytree(root/name,stage/name,ignore=shutil.ignore_patterns("__pycache__"))
        for name in ("release.json","enchantedarmsrecomp_manifest.toml",".local/installation.json"):
            shutil.copy2(root/name,stage/name)
        game=stage/".local/game"
        shutil.copytree(base,game)
        for name,data in changes.items():
            path=game/name
            path.write_bytes(data)
            check(path.read_bytes()==data,"Write failure")
        settings.update(BuildLocation="",SaveLocation="",TexturePack="",ExtraScenes=False,
                        ScenePack="",Ps3Iso="",CheatInfiniteHP=False,CheatInfiniteEP=False,
                        CheatInfiniteMoney=False,CheatInfiniteSP=False,CheatMoneyMultiplier=1,
                        CheatExperienceMultiplier=1)
        (stage/".local/launcher.json").write_text(json.dumps(settings),encoding="utf-8")
        if cafeteria:
            shutil.copytree(saves,stage/"Saves")
        mode = "Campaign" if natural else "Cafeteria reload" if cafeteria else ("Chimera" if chimera_only else "30 golems")
        (stage/".local/golem-test.txt").write_text(mode)
        subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                        "-File", str(root/"scripts/build-launcher.ps1"),
                        "-OutputPath", str(stage/"EnchantedArmsLauncher.exe")], check=True)
        stage.rename(destination)


def game_changes(base, offline, ps3_iso, chimera_only=False, cafeteria=None, natural=True):
    with ps3_iso.open("rb") as stream:
        directory=joliet(stream)
        changes=effects(lambda name:(base/name).read_bytes(),stream,directory)
        donor={}
        for name,digest in PS3.items():
            pos,length=directory[name]
            check(length <= (5300000 if name=="menu/field.tpf" else 100000),"Unexpected PS3 data length")
            stream.seek(pos)
            donor[name]=verified(stream.read(length),digest,name)
    def original(name):
        return (base/name).read_bytes()
    tables = ("battle/battleinitparam.bnd", "param/initparam.bnd")
    loose = (
        "battle/skillanimparam.bin", "battle/skilleventparam.bin", "battle/skillparam3.bin",
        "battle/unitbattleparam.bin", "battle/unitparam.bin", "battle/unitvoiceparam.bin",
        "param/creategolemparam.bin", "param/golemrecipeparam.bin", "param/itemparam.bin",
    )
    for name in tables:
        verified(original(name),TABLES[name],name)
        changes[name]=(offline/name).read_bytes()
    for name in loose:
        changes[name]=(offline/name).read_bytes()
    verified(b"".join(changes[n] for n in tables+loose),
             "53f54510b23c75b21532f753ca71aaa1c8a9a500d777e852f0d0ebf06e0ca62e", "merged golem tables")
    roster=add_roster(original("param/newgameparam.bin"),donor["param/newgameparam.bin"])
    changes["param/newgameparam.bin"]=roster
    init="param/initparam.bnd"
    face = "menu/facemap.dat"
    changes[face] = donor[face]
    changes["menu/field.xpr"] = portraits(original("menu/field.xpr"), original(face),
                                          donor[face], donor["menu/field.tpf"])
    changes[init]=rebuild(changes[init],{"newgameparam.bin":roster, "facemap.dat":donor[face]})
    cpm="chr/chrprmcnv.cpm"
    changes[cpm]=character_params(original(cpm),donor[cpm])
    listing="chr/chrlist.txt"
    check(donor[listing].startswith(original(listing)),"Character list mismatch")
    changes[listing]=donor[listing]
    ranges="param/skillrange.bin"
    check(donor[ranges][16:1040]==original(ranges)[16:],"Range table mismatch")
    changes[ranges]=donor[ranges]
    param="param/parameter.bnd"
    changes[param]=rebuild(verified(original(param),"22988c2bd8de558dcefcb12c01b180eada3d94b90536a51041ec4062e51d43ea",param),
                           {"skillrange.bin":donor[ranges]})
    skills=rows(changes["battle/skillparam3.bin"],80)
    newskills=skills.keys()-rows(original("battle/skillparam3.bin"),80).keys()
    for name,width in (("namelist.txt",8),("itemlist2.txt",16),("skilllist.txt",12)):
        changes["text/"+name]=merge_strings(original("text/"+name),donor["text/jp/"+name],width,
                                              newskills if width==12 else set(IDS))
    units=rows(changes["battle/unitparam.bin"],208)
    battle=rows(changes["battle/unitbattleparam.bin"],48)
    repair_labels(changes,donor)
    labels=strings(entries(changes[init])["skilllist.txt"][2],12)
    bundles=[(offline/f"chr/c{i}comp.bnd").read_bytes() for i in IDS]
    verified(b"".join(bundles),CHARACTERS,"golem bundles")
    for i,blob in zip(IDS,bundles):
        check(i+9 in battle and u32(units[i+9],4)==i,"Missing party variant")
        for k in struct.unpack_from(">9I",units[i+9],64):
            check(not k or (k in skills and k in labels),"Missing skill")
        changes[f"chr/c{i}comp.bnd"]=convert_model(blob,i)
    event="event/lua/m00_00_00.out"
    if natural:
        from golem_campaign import campaign
        check(not cafeteria and not chimera_only,"Campaign must start without test grants")
        with ps3_iso.open("rb") as stream:
            campaign(base,changes,stream,joliet(stream))
    elif cafeteria:
        from golem_save_check import audit
        check(not chimera_only and (cafeteria/".local/golem-test.txt").read_text()=="Chimera",
              "Use the separate Chimera test as the source")
        saves = cafeteria/"Saves"
        slot = saves/"B13EBABEBABEBABE/555307E6/00000001/eMSaveData_00/fromsoftware.txt"
        check(saves.resolve() == saves and all(path.resolve()==path for path in saves.rglob("*")),
              "Linked save folders are not supported")
        state = audit(slot.read_bytes())
        check(len(state)==142 and all(state[k][0]==1 for k in (10,20,30,7209)),
              "Expected a post-recruitment cafeteria save in slot 1")
        changes[event]=cafeteria_reload(original(event))
    else:
        changes[event]=recruit(original(event),IDS[:1] if chimera_only else IDS)
    return changes


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination",type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--chimera-only",action="store_true")
    mode.add_argument("--cafeteria",type=Path,help="Closed Chimera test folder with a cafeteria save in Data 1")
    mode.add_argument("--campaign",action="store_true")
    args=parser.parse_args()
    build(Path(__file__).resolve().parents[1],args.destination.resolve(),args.chimera_only,
          args.cafeteria.resolve() if args.cafeteria else None,args.campaign)

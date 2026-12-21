"""Build ten isolated party fixtures from a post-Chimera test save."""
from pathlib import Path
import sys
import struct
import shutil
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parent))
from golem_campaign import sections, assemble, unpack_map, repack_map, events
from golem_save_check import audit, IDS
from ps3_tables import check, u32


def formation(ids):
    return struct.pack(">4s4I"+"H"*len(ids),b"FORM",16,65536,4+2*len(ids),len(ids),*ids)


def party_save(data, group):
    state=audit(data)
    check(all(state[k+9][0]==1 for k in IDS),"Data 2 must have all golems")
    start=data.index(b"PRTY\0\0\0\x10")+36
    end=data.index(b"CARR\0\0\0\x10",start)
    check(data[start:end]==formation([10,7200])+formation([20,30,*IDS[1:]]),
          "Expected the original post-Chimera formation")
    active=[10,*group]
    reserve=[20,30,*[k for k in IDS if k not in group]]
    replacement=formation(active)+formation(reserve)
    check(len(replacement)==end-start and len(set(active+reserve))==33,"Invalid party")
    result=data[:start]+replacement+data[end:]
    check(audit(result)==state,"Character data changed")
    return result


def practice_units(data):
    # Reduce only Sleepnil's enemy variant in this standalone test. Leave the
    # player variant, party layout, victory trigger and campaign data intact.
    from ps3_tables import rows
    units=rows(data,208)
    pos=48+8*len(units)+208*list(units).index(7218)
    out=bytearray(data)
    struct.pack_into(">II",out,pos+20,1,65)
    struct.pack_into(">HHHH",out,pos+32,2,10,10,10)
    struct.pack_into(">I",out,pos+40,10)
    check(rows(out,208)[7219]==units[7219],"Unexpected ally change")
    return out


def practice(game):
    from ps3_tables import entries, rebuild
    path=game/"battle/battleinitparam.bnd"
    raw=path.read_bytes()
    data=practice_units(entries(raw)["unitparam.bin"][2])
    for target,blob in ((game/"battle/unitparam.bin",data),(path,rebuild(raw,{"unitparam.bin":data}))):
        tmp=target.with_suffix(".practice")
        tmp.write_bytes(blob)
        tmp.replace(target)


def reward_control(save, slot):
    """New test slot at the exit with Chimera active and Sleepnil unowned."""
    import re
    current=save/"00000001/eMSaveData_01"
    first=(save/"00000001/eMSaveData_00/fromsoftware.txt").read_bytes()
    blob=bytearray((current/"fromsoftware.txt").read_bytes())
    key=7219
    check(audit(first)[key][0]==0 and audit(blob)[key][0]==1,"Wrong control saves")
    for marker,identity,offset,length in ((b"CHAR",key,84,1020),(b"ITEM",7210,16,80)):
        def locate(data):
            return next(m.start() for m in re.finditer(marker+b"\0\0\0\x10",data)
                        if u32(data,m.start()+offset)==identity)
        i,j=locate(blob),locate(first)
        check(u32(blob,i+12)+16==length==u32(first,j+12)+16,"Unexpected record")
        blob[i:i+length]=first[j:j+length]
    pos=blob.index(b"PRTY\0\0\0\x10")
    before=formation([10,7200])+formation([20,30,*IDS[1:]])
    after=formation([10,7200])+formation([20,30,*IDS[2:]])
    check(blob[pos+36:pos+36+len(before)]==before,"Unexpected party order")
    blob[pos+36:pos+36+len(before)]=after
    blob.extend(bytes(2))
    for i in (12,pos+12):
        struct.pack_into(">I",blob,i,u32(blob,i)-2)
    check(audit(blob)[key][0]==0 and blob[pos+16+u32(blob,pos+12):][:4]==b"WRLD",
          "Invalid control")
    name="eMSaveData_00"
    target=slot/"00000001"/name
    header=slot/"Headers/00000001"/(name+".header")
    check(not target.exists() and not header.exists(),"Data 1 is occupied")
    target.mkdir()
    shutil.copy2(current/"__thumbnail.png",target/"__thumbnail.png")
    (target/"fromsoftware.txt").write_bytes(blob)
    shutil.copy2(save/"Headers/00000001/eMSaveData_01.header",header)


def team_slot(save,slot,index,group):
    check(1<=index<=7 and 0<=group<10,"Invalid trial slot")
    name=f"eMSaveData_{index:02}"
    out=slot/"00000001"/name
    template=save/"00000001/eMSaveData_01"
    if index!=1 or not out.exists():
        shutil.copytree(template,out)
        shutil.copy2(save/"Headers/00000001/eMSaveData_01.header",
                     slot/"Headers/00000001"/(name+".header"))
    blob=(template/"fromsoftware.txt").read_bytes()
    (out/"fromsoftware.txt").write_bytes(party_save(blob,IDS[1+3*group:4+3*group]))


def second_slots(save,stage):
    slot=stage/"Saves/B13EBABEBABEBABE/555307E6"
    shutil.copytree(save,slot,ignore=shutil.ignore_patterns("eMSaveData_*"))
    reward_control(save,slot)
    for j in range(3):
        team_slot(save,slot,j+1,j+7)


def trials(source,campaign,dest,second=False):
    check(not dest.exists(),"Use a fresh trial folder")
    save=source/"Saves/B13EBABEBABEBABE/555307E6"
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        stage=Path(tmp)/"stage"
        shutil.copytree(campaign,stage,ignore=shutil.ignore_patterns("Saves","runtime","logs","save-location.json"))
        if second:
            second_slots(save,stage)
        else:
            slot=stage/"Saves/B13EBABEBABEBABE/555307E6"
            shutil.copytree(save,slot)
            for j in range(7):
                team_slot(save,slot,j+1,j)
        game=stage/".local/game"
        practice(game)
        path=game/"map/m00_00_00/m00_00_00map.bnd"
        # Same battle trigger used by the campaign, moved beside the cafeteria save.
        donor=unpack_map((game/"map/m27_03_00/m27_03_00map.bnd").read_bytes())[0]
        groups=sections(donor)
        actor=next(v for v in groups[3][2] if u32(v,56)==721099)
        struct.pack_into(">fff",actor,20,3830,0,0)
        path.write_bytes(repack_map(path.read_bytes(),assemble(groups),"m00_00_00",
                                    [(8000,7210,83163)],actor))
        script=game/"event/lua/m00_00_00.out"
        script.write_bytes(events(script.read_bytes(),(game/"event/lua/m27_03_00.out").read_bytes(),
                                  [(8000,7210,83163)]))
        (stage/".local/golem-test.txt").write_text("Battle trials")
        stage.rename(dest)


if __name__=="__main__":
    source,campaign,dest=(Path(n).resolve() for n in sys.argv[1:])
    trials(source,campaign,dest)
    trials(source,campaign,Path(str(dest)+" 2"),second=True)

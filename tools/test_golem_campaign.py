"""Run against a local campaign build and its separate battle trial saves."""
import math
import os
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parent))
from golem_campaign import FIELD_POSES, BATTLES, CHESTS, REWARDS, parse, party_rows, sections, unpack_map
from golem_save_check import audit, IDS
from ps3_tables import entries, rows, strings, u32


def simulate(proto, result=0, flag=0):
    """Run only the straight-line Lua 5.0 instructions used by golem callbacks."""
    registers=[None]*proto["stack"]
    effects=[]
    pc=0
    for _ in range(64):
        w=proto["code"][pc]
        pc+=1
        op,a,b,c=w&63,w>>24,(w>>15)&511,(w>>6)&511
        bx=(w>>6)&262143
        if op in (1,5):
            registers[a]=proto["k"][bx]
        elif op==25:
            fn=registers[a]
            args=tuple(registers[a+1:a+b])
            if fn=="EM_Event_GetBattleResult":
                registers[a]=result
            elif fn=="EM_Event_GetFlag":
                registers[a]=flag
            else:
                effects.append((fn,*args))
        elif op==21:
            if (registers[b]==proto["k"][c-250])!=bool(a):
                pc+=1
        elif op==20:
            pc+=bx-131071
        elif op==27:
            return effects
        else:
            raise AssertionError(f"Unexpected opcode {op}")
    raise AssertionError("Callback did not return")


@unittest.skipUnless(os.getenv("EA_CAMPAIGN"), "requires a local campaign")
class CampaignTests(unittest.TestCase):
    def setUp(self):
        self.root=Path(os.environ["EA_CAMPAIGN"])
        if not (self.root/"default.xex").is_file():
            self.root=self.root/".local/game"
        self.init=entries((self.root/"param/initparam.bnd").read_bytes())
        self.units=rows((self.root/"battle/unitparam.bin").read_bytes(),208)

    def test_all_routes(self):
        items=rows(self.init["itemparam.bin"][2],96)
        recipes=rows(self.init["golemrecipeparam.bin"][2],32)
        offers={i for i in IDS if items[i][51] and (u32(items[i],36) or u32(items[i],40))}
        self.assertEqual(len(offers),12)
        self.assertEqual(offers|set(CHESTS.values())|set(REWARDS.values())|
                         {key for _,_,key,_ in BATTLES},set(IDS))
        for i in IDS:
            self.assertEqual(u32(recipes[i],0),i)
            self.assertEqual(struct.unpack_from(">H",items[i],28)[0],i+9)
            for offset in (4,8,12):
                self.assertIn(struct.unpack_from(">H",recipes[i],offset)[0],items)
        for name,core in CHESTS.items():
            chests=[v for v in self.actors(name) if v[128:138]==b"o0200_0000"]
            self.assertEqual(len(chests),1)
            self.assertEqual(struct.unpack_from(">III",chests[0],304),(core,1,0xffffffff))
        for name,core in REWARDS.items():
            script=self.script(name)
            self.assertEqual(script["ON_WAIT_0002"]["k"][11],core)
            self.assertIn("EM_Event_AddItem",script["ON_WAIT_0002"]["k"])

    def actors(self,name):
        path=self.root/f"map/{name}/{name}map.bnd"
        return sections(unpack_map(path.read_bytes())[0])[3][2]

    def script(self,name):
        data=(self.root/f"event/lua/{name}.out").read_bytes()
        self.assertNotIn(b"EM_Event_AddItem_AfterBattle",data)
        return {q.get("name"):q for q in parse(data)["p"]}

    def test_field_poses(self):
        self.assertTrue(set(FIELD_POSES) <= {(n,k) for n,_,k,_ in BATTLES})
        for (name, core), (x,y,z,yaw) in FIELD_POSES.items():
            with self.subTest(name=name, core=core):
                parts = self.actors(name)
                guard, = [p for p in parts if u32(p,56)==core*100+99]
                self.assertEqual(guard[20:44], struct.pack(">6f",x,y,z,0.,yaw,0.))
                angle = math.radians(yaw)
                for obj in parts:
                    if obj[128:133] not in (b"o0200", b"o1701"):
                        continue
                    ox,oy,oz = struct.unpack_from(">fff",obj,20)
                    if abs(oy-y)>150:
                        continue
                    # Leave both the guard and the interaction path clear.
                    self.assertGreater(math.hypot(x-ox,z-oz), 200)
                    # The approaching player needs less room than a winged guard.
                    for step in range(20,241,20):
                        self.assertGreater(math.hypot(x-step*math.sin(angle)-ox,
                                                      z-step*math.cos(angle)-oz), 125)

    def test_encounters(self):
        flags=(self.root/"event/flag.dat").read_bytes()
        seen=set()
        for name,event,core,party in BATTLES:
            actors=self.actors(name)
            trigger=[v for v in actors if u32(v,56)==core*100+99]
            self.assertEqual(len(trigger),1)
            self.assertEqual(u32(trigger[0],72),event)
            self.assertTrue(any(u32(v,56)==990899 for v in actors))
            script=self.script(name)
            self.assertEqual(script[f"ON_ACTION_{event}"]["k"][2],party)
            clear=script[f"ON_CLEAR_{event+1}"]
            self.assertEqual(clear["k"][2:5],["EM_Event_AddItem",core,1])
            self.assertEqual(clear["code"],self.script("m61_02_00")["ON_CLEAR_8001"]["code"])
            flag=int(clear["k"][9])
            self.assertIn(flag,{u32(flags,j) for j in range(16,len(flags),8)})
            self.assertNotIn(flag,seen)
            seen.add(flag)
            hide=("EM_Event_SetChrDummyPos",core*100+99,990899)
            self.assertEqual(simulate(clear,result=0),[
                ("EM_Event_AddItem",core,1,0),hide,("EM_Event_SetFlag",flag,2)])
            for result in (1,2):
                self.assertEqual(simulate(clear,result=result),[])
            self.assertEqual(simulate(script[f"ON_INIT_{event}"],flag=2),[hide])
            self.assertEqual(simulate(script[f"ON_INIT_{event}"],flag=0),[])

    def test_formation_slots(self):
        packed=entries((self.root/"param/parameter.bnd").read_bytes())
        for data in (packed["partydata.bin"][2],(self.root/"battle/partydata.bin").read_bytes()):
            parties=party_rows(data)
            for party in range(83162,83179):
                _,v=parties[party]
                count=u32(v,12)
                for i in range(count):
                    self.assertIn(u32(v,40+i*8),self.units)
                for i in range(u32(v,32)):
                    pos=u32(data,20)+(u32(v,36)+i)*12
                    self.assertEqual(u32(data,pos),count)
                    self.assertLessEqual(u32(data,24)+(u32(data,pos+8)+count)*4,len(data))

    def test_skill_text(self):
        labels=strings(self.init["skilllist.txt"][2],12)
        skills=rows((self.root/"battle/skillparam3.bin").read_bytes(),80)
        for key in IDS:
            ids=[i for i in struct.unpack_from(">9I",self.units[key+9],64) if i]
            self.assertTrue(ids)
            for i in ids:
                self.assertIn(i,skills)
                self.assertTrue(all(s.decode("utf-16be").strip("\0 ") for s in labels[i]),(key,i))

    @unittest.skipUnless(os.getenv("EA_TRIALS"),"requires trial saves")
    def test_trial_roster(self):
        folder=Path(os.environ["EA_TRIALS"])
        seen=[]
        second=Path(str(folder)+" 2")
        control=next((second/"Saves").rglob("eMSaveData_00/fromsoftware.txt")).read_bytes()
        self.assertEqual(audit(control)[7219][0],0)
        self.assertEqual(struct.unpack_from(">IHH",control,control.index(b"FORM\0\0\0\x10")+16),(2,10,7200))
        for bank,j in [(folder,i) for i in range(1,8)]+[(second,i) for i in range(1,4)]:
            self.assertTrue(next((bank/"Saves").rglob(f"eMSaveData_{j:02}.header")).is_file())
            data=next((bank/"Saves").rglob(f"eMSaveData_{j:02}/fromsoftware.txt")).read_bytes()
            state=audit(data)
            pos=data.index(b"FORM\x00\x00\x00\x10")
            active=struct.unpack_from(">"+str(u32(data,pos+16))+"H",data,pos+20)
            self.assertEqual(active[0],10)
            for ally in active[1:]:
                self.assertEqual(state[ally+9][0],1)
                seen.append(ally)
        self.assertEqual(tuple(seen),IDS[1:])
        self.assertEqual((folder/".local/game/param/initparam.bnd").read_bytes(),
                         (self.root/"param/initparam.bnd").read_bytes())


if __name__=="__main__":
    unittest.main()

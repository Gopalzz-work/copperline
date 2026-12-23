from sim import *
R=random.Random(1)
d=make(R,{'kind':'offmix','n':6});write('p1',d,(100000000,-140000000));board('p1.kicad_pcb',d,(100,140))
for b in('p1.kicad_pcb',None):
    j=chk('p1',b);print(fl(j) if 'checks' in j else j,nc(j)[:0]);print([ (f['check'],f['code'],f['object'],f.get('other')) for f in j.get('failures',[]) if f['check'] in('drill','connections','copper')]);print([x for x in nc(j) if x[0] in('drill','connections','copper')],j.get('netlist_origin'))

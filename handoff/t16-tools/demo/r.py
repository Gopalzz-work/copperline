import pcbnew,subprocess,glob,json,random,os,sys
def check(pcb,pro):
    b=pcbnew.LoadBoard(pcb); ds=b.GetDesignSettings()
    names=[str(n) for n in b.GetNetsByName().keys()]
    out=subprocess.run(['./r',pro],input='\n'.join(names)+'\n',capture_output=True,text=True)
    if out.stderr: print(out.stderr[:1000])
    L=out.stdout.split('\n')
    if L[0].startswith('ERR'): print(pcb,L[0]); return
    want=[ds.m_MinClearance,ds.m_TrackMinWidth,ds.m_ViasMinAnnularWidth,ds.m_ViasMinSize,ds.m_MinThroughDrill,ds.m_HoleToHoleMin,ds.m_HoleClearance,ds.m_CopperEdgeClearance if ds.m_CopperEdgeClearance>=0 else -1]
    if want!=[int(x) for x in L[0].split()]: print('MIN',pcb,want,L[0])
    bad=0;err=0;cl=set()
    for (name,net),l in zip(b.GetNetsByName().items(),L[1:]):
        c=net.GetNetClassSlow()
        dr=max(c.GetViaDrill(),want[4])
        w=[max(c.GetClearance(),want[0]),max(c.GetTrackWidth(),want[1]),max(c.GetViaDiameter(),want[3],dr+2*want[2]),dr]
        cl.add(tuple(w))
        if l.startswith('ERR'): err+=1
        elif w!=[int(x) for x in l.split()]:
            bad+=1
            if bad<4: print(' BAD',name,w,l,c.GetName())
    print(os.path.basename(pcb),len(names),'classes',len(cl),'bad',bad,'refused',err)
if __name__=='__main__':
    for pro in sorted(glob.glob('/root/kisrc/demos/**/*.kicad_pro',recursive=True)):
        pcb=pro[:-4]+'_pcb'
        if os.path.exists(pro[:-10]+'.kicad_pcb'): check(pro[:-10]+'.kicad_pcb',pro)

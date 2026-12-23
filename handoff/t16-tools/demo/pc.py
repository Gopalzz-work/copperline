import pcbnew,shutil,json
D='/root/kisrc/demos/cm5_minima/CM5_MINIMA_3.kicad_pcb'
cur=None
for l in open('pt/log'):
    f=l.rstrip('\n').split('\t')
    if f[0]=='P':
        cur=None
        if f[2]!='1': continue
        t=open('pt/%s.kicad_pro'%f[1]).read()
        if not t: continue
        i=f[1]; b=pcbnew.CreateEmptyBoard(); 
        open('pt/q%s.kicad_pro'%i,'w').write(t)
        pcbnew.PCB_IO_MGR.Save(pcbnew.PCB_IO_MGR.KICAD_SEXP,'pt/q%s.kicad_pcb'%i,b)
        open('pt/q%s.kicad_pro'%i,'w').write(t)
        b=pcbnew.LoadBoard('pt/q%s.kicad_pcb'%i); ds=b.GetDesignSettings()
        want=[ds.m_MinClearance,ds.m_TrackMinWidth,ds.m_ViasMinAnnularWidth,ds.m_ViasMinSize,ds.m_MinThroughDrill,ds.m_HoleToHoleMin,ds.m_HoleClearance,ds.m_CopperEdgeClearance if ds.m_CopperEdgeClearance>=0 else -1]
        g=[int(x) for x in f[3].split(',')]
        print(i,'MIN', want==g, '' if want==g else (want,g)); cur=ds.m_NetSettings
    elif cur and f[1]=='1' and f[2]:
        c=cur.GetEffectiveNetClass(f[2]); dr=max(c.GetViaDrill(),want[4])
        w=[max(c.GetClearance(),want[0]),max(c.GetTrackWidth(),want[1]),max(c.GetViaDiameter(),want[3],dr+2*want[2]),dr]
        g=[int(x) for x in f[3].split(',')]
        print('  ',f[2],w==g,'' if w==g else (w,g))

import random,re,shutil,os,sys,csv
from run1 import *
R=random.Random(int(sys.argv[1]));miss=0;n=0;from collections import Counter;C=Counter();M=Counter()
bs=['StickHub','video','Arduino_Mega','STM_Nucleo64_Morpho','BeagleBone-Black-Cape']
base={b:(fl(chk('out_'+b,'bd/%s.kicad_pcb'%b))) for b in bs};print(base)
W='ffw'+sys.argv[1]
for it in range(int(sys.argv[2])):
    b=R.choice(bs);shutil.rmtree(W,ignore_errors=True);shutil.copytree('out_'+b,W);bd='bd/%s.kicad_pcb'%b
    fs=os.listdir(W);k=R.choice(['delflash','moveflash','deldraw','apsize','delhole','movehole','holesize','delpos','rotpos','movepos','swap','delmask','delnet','sidepos','delfile','edge','netname','delregion','silkmove'])
    def g(p):
        z=[f for f in fs if re.search(p,f)];return W+'/'+R.choice(z) if z else None
    try:
        if k in('delflash','moveflash','deldraw','apsize','netname','delregion'):f=g(r'_Cu\.(g|G)')
        elif k=='delmask':f=g(r'Mask|Paste')
        elif k in('delhole','movehole','holesize'):f=g(r'\.drl$')
        elif k in('delpos','rotpos','movepos','sidepos'):f=g('pos.csv')
        elif k=='edge':f=g('Edge')
        elif k=='delnet':f=g('d356')
        elif k=='silkmove':f=g('Silk')
        elif k=='delfile':
            f=g(r'gtl|gbl|gts|gbs|gm1|drl|pos|bom|d356|gbrjob');os.remove(f);f=None
        elif k=='swap':
            a,c=R.choice([('F_Cu.gtl','B_Cu.gbl'),('F_Mask.gts','B_Mask.gbs')]);p=[x for x in fs if x.endswith(a)][0];q=[x for x in fs if x.endswith(c)][0]
            A=open(W+'/'+p).read();B=open(W+'/'+q).read()
            for u,v in((',Top',',Bot'),):
                pass
            fa=re.search(r'%TF.FileFunction,[^*]*',A)[0];fb=re.search(r'%TF.FileFunction,[^*]*',B)[0]
            open(W+'/'+p,'w').write(B.replace(fb,fa));open(W+'/'+q,'w').write(A.replace(fa,fb));f=None
        if f:
            L=open(f,encoding='utf-8').read().split('\n')
            def pick(p):
                z=[i for i,x in enumerate(L) if re.match(p,x)];return R.choice(z)
            if k in('delflash','delmask'):i=pick(r'X.*D03\*');w=L[i];del L[i]
            elif k in('moveflash',):
                i=pick(r'X.*D03\*');w=L[i];L[i]=re.sub(r'X(-?\d+)',lambda m:'X%d'%(int(m[1])+R.choice([-1,1])*60000),L[i])
            elif k in('deldraw','edge'):
                i=pick(r'X.*D01\*');w=L[i];L[i]=L[i].replace('D01','D02')
            elif k=='apsize':
                i=pick(r'%ADD\d+[CRO],');w=L[i];L[i]=re.sub(r',(\d+\.\d+)',lambda m:',%.6f'%(float(m[1])+.05),L[i])
            elif k in('delhole',):i=pick(r'X[-\d.]+Y');w=L[i];del L[i]
            elif k=='movehole':i=pick(r'X[-\d.]+Y');w=L[i];L[i]=re.sub(r'X(-?[\d.]+)',lambda m:'X%.3f'%(float(m[1])+.1),L[i])
            elif k=='holesize':i=pick(r'T\d+C');w=L[i];L[i]=re.sub(r'C([\d.]+)',lambda m:'C%.3f'%(float(m[1])+.1),L[i])
            elif k=='delpos':i=R.randrange(1,len(L)-1);w=L[i];del L[i]
            elif k in('rotpos','movepos','sidepos'):
                i=R.randrange(1,len(L)-1);w=L[i];r=next(csv.reader([L[i]]))
                if k=='rotpos':r[-2]='%f'%((float(r[-2])+R.choice([90,180,270]))%360)
                elif k=='movepos':r[-4]='%f'%(float(r[-4])+.2)
                else:r[-1]='top' if r[-1]=='bottom' else 'bottom'
                L[i]=','.join('"%s"'%x if q<3 else x for q,x in enumerate(r))
            elif k=='delnet':i=pick(r'3[12]7');w=L[i];del L[i]
            elif k=='netname':i=pick(r'%TO.N,.');w=L[i];L[i]='%TO.N,ZZZ*%'
            elif k=='delregion':
                i=pick(r'G36');e=next(q for q in range(i,len(L)) if L[q].startswith('G37'));w='';del L[i:e+1]
            elif k=='silkmove':continue
            open(f,'w',encoding='utf-8').write('\n'.join(L))
        else:w=''
    except (IndexError,TypeError,StopIteration) as e:continue
    j=chk(W,bd);n+=1;C[k]+=1;x=fl(j)
    if x==base[b] or j.get('stderr') or 'bad' in j:
        M[k]+=1;print(k,b,f,w[:100],j.get('rc'),x,nc(j)[:3],flush=True)
print(n,C,M)

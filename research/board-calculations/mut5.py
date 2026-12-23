import subprocess,os,shutil,tempfile
from concurrent.futures import ThreadPoolExecutor
here=os.path.dirname(os.path.abspath(__file__)); root=os.path.abspath(here+'/../..')+'/'; S=tempfile.mkdtemp(); allsrc=["calc_via","calc_return","calc_field","calc_field_grid","calc_field_solve","calc_field_width","calc"]
F='test_calc_field'
B='test_calc_field_band';V='test_calc_via'
M=[('calc_field_solve','            work->direction[node] = 0.0;',';',F),
('calc_field_grid','gap > 2.0 * coat','gap > 1e12 * coat',F),
('calc_field','trace->width_lower_nm < trace->width_upper_nm\n                              ? trace->width_lower_nm : trace->width_upper_nm;','trace->width_upper_nm;',B),
('calc_field','trace->width_lower_nm < trace->width_upper_nm\n                              ? trace->width_lower_nm : trace->width_upper_nm;','trace->width_lower_nm;',B),
('calc_field','at 3 heights or less','at 6 heights or less',B),
('calc_via','{"dimension of the via", CP_CALC_METRE, 1e-4, 1e-2}','{"dimension of the via", CP_CALC_METRE, 1e-5, 1e-2}',V),
('calc_via','{"dimension of the via", CP_CALC_METRE, 1e-4, 1e-2}','{"dimension of the via", CP_CALC_METRE, 1e-4, 2e-2}',V)]
def run(k):
    f,a,b,t=M[k]; s=open(root+'engine/src/%s.c'%f).read()
    if a not in s: return 'NOTFOUND',M[k]
    d='%s/mut/x_%d'%(S,k); shutil.rmtree(d,ignore_errors=True); os.makedirs(d); open(d+'/m.c','w').write(s.replace(a,b,1))
    # A change of calc_field.c can fail in the impedance test or in the frequency test.
    first=''
    for name in ((t,'test_calc_field_band') if t=='test_calc_field' else (t,)):
        r=subprocess.run(['gcc','-std=c11','-O2','-I'+root+'engine/src',root+'engine/tests/%s.c'%name,d+'/m.c']+[root+'engine/src/%s.c'%x for x in allsrc if x!=f]+[root+'engine/src/text.c',here+'/stub.c','-lm','-o',d+'/t'],capture_output=True,text=True)
        if r.returncode: return 'NOCOMPILE '+r.stderr[:200],M[k]
        r=subprocess.run([d+'/t'],capture_output=True,text=True,timeout=120); first=r.stdout.split('\n')[0]
        if r.returncode: return 'killed',M[k],first
    return 'SURVIVED',M[k],first
with ThreadPoolExecutor(4) as ex:
    for o in ex.map(run,range(len(M))): print(o[0],o[1][0],'|',o[1][1][:60].replace('\n',' '),'->',o[1][2][:30],'|',o[-1] if isinstance(o[-1],str) else '')

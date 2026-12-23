import subprocess,os,shutil,tempfile
from concurrent.futures import ThreadPoolExecutor
here=os.path.dirname(os.path.abspath(__file__)); root=os.path.abspath(here+'/../..')+'/'; S=tempfile.mkdtemp(); allsrc=["calc_via","calc_return","calc_field","calc_field_grid","calc_field_solve","calc_field_width","calc"]
F='test_calc_field'
M=[('calc_field','last * (1.0 + added + spread)','last * (1.0)',F),('calc_field','last * (1.0 + added + spread)','last * (1.0 + added)',F),('calc_field','last * (1.0 + added + spread)','last * (1.0 + spread)',F),
('calc_field','high * (1.0 + added + spread)','high * (1.0 + added)',F),('calc_field','high * (1.0 + added + spread)','high * (1.0 + spread)',F),('calc_field','low * (1.0 - spread)','low',F),
('calc_field','        thin.upper[0].thickness_nm += depth;','        ;',F),('calc_field','        thin.pair_gap_nm += depth;','        ;',F),('calc_field','        thin.ground_gap_nm += depth;','        ;',F),('calc_field','    thin.lower[0].thickness_nm += depth;','    ;',F),
('calc_field','beside.permittivity = trace->coat.permittivity;',';',F),('calc_field','beside.permittivity = trace->side_permittivity;',';',F),
('calc_field','                          + coat_height(trace);\n    const CpFieldRange','                          ;\n    const CpFieldRange',F),('calc_field','(double)trace->thickness_nm + coat_height(trace)','(double)trace->thickness_nm',F),('calc_field','(double)trace->thickness_nm + coat_height(trace)','coat_height(trace)',F),
('calc_field','trace->coat.laminate_nm > trace->coat.trace_nm','trace->coat.laminate_nm < trace->coat.trace_nm',F),
('calc_field','dispersion_factor = 1.0','dispersion_factor = 0.8',F),('calc_field','1.0, 3.0}','1.0, 3.1}',F),
('calc_field','                  && cp_calc_require(result, CONTRAST,\n                                     permittivity.high / permittivity.low));',');',F),
('calc_field','ceil(2.0 * field_limits','ceil(20.0 * field_limits',F),('calc_field','nearest = fmin(nearest, (double)trace->ground_gap_nm);',';',F),('calc_field','nearest = fmin(nearest, (double)trace->pair_gap_nm);',';',F),('calc_field','nearest = fmin(nearest, height_of(trace->upper, trace->upper_count));',';',F),
('calc_field_grid','    grid->coat_ground = find_line(sides[COAT_GROUND], x, end);','    grid->coat_ground = end;',F),
('calc_via','loop_low = 0.9','loop_low = 1.0','test_calc_via'),('calc_via','loop_high = 1.15','loop_high = 1.0','test_calc_via'),('calc_via','1.4 * scale','1.0 * scale','test_calc_via'),('calc_via','return_far = 20.0','return_far = 15.0','test_calc_via'),('calc_via','return_near = 1.5','return_near = 2.0','test_calc_via'),
('calc_return','(far + thick + spread) / (all + spread)','(far + thick) / all','test_calc_return'),('calc_return','far / (all + spread)','far / all','test_calc_return'),('calc_return','fmax(value, share_within(best, distance))','share_within(best, distance)','test_calc_return'),
('calc_field_width','trace->width_lower_nm >= 0 && trace->width_upper_nm >= 0','trace->width_lower_nm >= 0','test_calc_field_width'),('calc_field_width','trace->width_lower_nm >= 0 && trace->width_upper_nm >= 0','trace->width_upper_nm >= 0','test_calc_field_width')]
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

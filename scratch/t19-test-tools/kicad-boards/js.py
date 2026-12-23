from ev import *
D13='j_utf'
def mk(): shutil.rmtree(D13,ignore_errors=True);shutil.copytree('oa_osc3',D13)
def run(tag,b=None):
  r=subprocess.run([BIN,'check','package',D13,'--profile','/home/user/copperline/profiles/fab-jlcpcb.json']+(['--board','osc3.kicad_pcb'] if b else []),capture_output=True)
  try: r.stdout.decode('utf-8');j=json.loads(r.stdout);print(tag,r.returncode,'json ok',j.get('ok'),fails(j))
  except Exception as e:print(tag,r.returncode,'BROKEN',e,r.stdout[:200])
mk();p=D13+'/x-pos.csv';t=open(p,'rb').read();open(p,'wb').write(t.replace(b'"R1"',b'"R\xff\x01"'));run('badbyte',1)
mk();t=open(p,'rb').read();open(p,'wb').write(t.replace(b'"R1"',b'"'+'é'.encode()*120+b'"'));run('cut utf8',1)
mk();g=glob.glob(D13+'/*F_Cu.gtl')[0];t=open(g,'rb').read();open(g,'wb').write(t.replace(b'R1_1',b'\xff\xfe"\\\x02'));run('gerber net',1)
mk();g=glob.glob(D13+'/*F_Cu.gtl')[0];t=open(g,'rb').read();open(g,'wb').write(t.replace(b'R1_1',b'\\uD800\\u0001'));run('surrogate',1)
mk();open(D13+'/\x01"b\\ad\n.txt','w').write('x');run('filename',1)
mk();open((D13+'/').encode()+b'\xff\xfe.gbr','w').write('x');run('filename2',1)
mk();open(D13+'/zz.gbr','wb').write(b'%TF.FileFunction,\xff\xfe"\\x*%\n%TF.ProjectId,a"\xc3,b,c*%\nM02*\n');run('attr',1)

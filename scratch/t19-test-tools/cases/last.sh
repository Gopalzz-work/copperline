# show the last failing report in the case log
S=/path/to/work
python3 - $S/w/$1.log <<'P'
import sys,re,json
t=open(sys.argv[1]).read(); i=t.find('{"schema"'); print(t[:i][-300:])
if i>=0:
    s=t[i:].replace('\n\n  ',''); 
    try: d,_=json.JSONDecoder(strict=False).raw_decode(s)
    except Exception as e: print(e, s[:1500]); sys.exit()
    json.dump(d,open('/path/to/work/w/last.json','w'))
P
python3 $S/t/show.py /path/to/work/w/last.json | cut -c1-900

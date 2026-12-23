import sys,subprocess,pcbnew
from shapely.geometry import Polygon,LineString,Point
from shapely.strtree import STRtree
f,net=sys.argv[1:3]
subprocess.run(['./job','d/%s.kicad_pcb'%f,'d/%s.kicad_pro'%f,'o.dsn','kd'],capture_output=True)
b=pcbnew.LoadBoard('d/%s.kicad_pcb'%f)

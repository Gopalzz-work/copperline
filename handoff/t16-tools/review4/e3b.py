from lib import *
smd=lambda n,num,l:f'(pad "{num}" smd rect (at 0 0) (size 0.6 0.6) (layers "{l}") (net "{n}"))'
b=rect(0,0,20,14)+fp(2,2,smd('A',1,'F.Cu'))+fp(15,9,smd('A',1,'F.Cu'))+'(segment (start 2 12) (end 9 12) (width 0.2) (layer "F.Cu") (net "A") (locked yes))'
for sl in ('F.Cu',0):
    j=json.loads(pro(cls=[dict(name="Z50",clearance=0.2,track_width=0.2,via_diameter=0.6,via_drill=0.3,priority=0,tuning_profile="P50")],pats=[dict(netclass="Z50",pattern="A")]))
    j["tuning_profiles"]={"meta":{"version":0},"tuning_profiles_impedance_geometric":[{"profile_name":"P50","type":0,"target_impedance":50.0,"enable_time_domain_tuning":False,"via_prop_delay":0,"layer_entries":[{"signal_layer":sl,"top_reference_layer":"B.Cu","bottom_reference_layer":"B.Cu","width":350000,"diff_pair_gap":0,"delay":0}],"via_overrides":[]}]}
    j["board"]["design_settings"]["rule_severities"]={"tuning_profile_track_geometries":"error"}
    p=write('e3',b,json.dumps(j)); show(drc(p))
    if sl=='F.Cu':
        o,r=route('tuning',p); show(drc(o))

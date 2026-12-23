import subprocess,shutil,os,sys
from multiprocessing import Pool
S='/tmp/rv/src/engine/src'
M=[
('dsn_board.c','double needed = (double)build->minimums.hole_clearance - ring;','double needed = 0.0 - ring;'),
('dsn_board.c','for (uint32_t i = 0U; i < index->counts.vias; ++i) {\n        const CpBoardVia *via = &index->vias[i];\n        uint32_t net','for (uint32_t i = 0U; i < 0U; ++i) {\n        const CpBoardVia *via = &index->vias[i];\n        uint32_t net'),
('dsn_board.c','? (int32_t)CP_DSN_ARC_ERROR_NM : 0;','? 0 : 0;'),
('dsn_board.c','job->hole_to_hole = build->minimums.hole_to_hole;','job->hole_to_hole = 0;'),
('dsn_board.c','job->hole_clearance = build->minimums.hole_clearance;','job->hole_clearance = 0;'),
('dsn_board.c','build->minimums.edge_clearance = build->default_rule.clearance;','build->minimums.edge_clearance = 0;'),
('dsn_board.c','build->routed_layers.bits[0] |= power ? 0U','build->routed_layers.bits[0] |= power ? 0U*1U'),
('dsn_pad.c','wire.width = cp_dsn_whole((double)wire.width + 2.0 * (double)CP_DSN_ARC_ERROR_NM);',''),
('dsn_pad.c','if (pad->drills.size > short_side(hole.size) && hole.size.x > 0) {','if (0) {'),
('dsn_pad.c','bare.bits[0] &= ~layers.present.bits[0] & via->layers.bits[0];','bare.bits[0] &= ~layers.present.bits[0];'),
('dsn_pad.c','build->area_clearance = cp_dsn_net_clearance(build, wire->net);','build->area_clearance = 1;'),
('dsn_pad.c','|| (track->arc && is_far(build, track->mid))','' ),
('dsn_pad.c','found = (bool)(routed && find_landing(build, &landing, pad, &record.position));','found = false;'),
('dsn_pad.c','plain = (bool)(plain && copper->size.x == via->size && copper->size.y == via->size);',''),
('dsn_pad.c','ring = smaller(ring, (sides - length) / sqrt(2.0) - (double)short_side(hole) / 2.0);',''),
('dsn_area.c','CpDsnKeepout area = {layers, shape, tracks, vias, 0};','CpDsnKeepout area = {layers, shape, true, true, 0};'),
('dsn_area.c','zone->outline_count != 1U || never_connects','never_connects'),
('dsn_area.c','zone->teardrop || zone->net','zone->net'),
('dsn_area.c','if (shape->fill == CP_BOARD_FILL_HATCH) {','if (0) {'),
('dsn_edge.c','if (square(at, start) > (double)JOIN_NM * (double)JOIN_NM) {','if (0) {'),
('dsn_edge.c','if (i != outer && !is_inside(&contours[i], &contours[outer], points)) {','if (0) {'),
('dsn_shape.c','double wider = has_arc(&shape) ? 2.0 * (double)CP_DSN_ARC_ERROR_NM : 0.0;','double wider = 0.0;'),
('dsn_keep.c','(double)wire->width / 2.0 + (double)CP_DSN_TOLERANCE_NM','(double)wire->width / 2.0'),
('dsn_keep.c','build->kept_vias[build->job_vias[i]] = vias[i].locked;',''),
('dsn_text.c','hash = (hash ^ lower(','hash = (hash ^ (uint32_t)(unsigned char)('),
('ses_check.c','if (zone && (left->no_zone || right->no_zone)) {','if (0) {'),
('ses_check.c','item.shape = shape_of(job, copper->hole_only ? &pad->hole : &copper->shape);','item.shape = shape_of(job, &copper->shape);'),
('ses_check.c','if (cp_ses_in_area(job, &complete, &layers, CP_SES_FOR_RULES)) {','if (0) {'),
('ses_check.c','if (!copper->hole_only && cp_dsn_layer_has','if (cp_dsn_layer_has'),
('ses_check.c','if (cp_ses_in_area(job, &shape, &type->layers, CP_SES_FOR_VIAS)) {','if (0) {'),
('dsn_rules.c','rule->via_size = larger(rule->via_size, size > INT32_MAX ? INT32_MAX : (int32_t)size);',''),
]
def run(k):
    f,a,b=M[k]; s=open(f'{S}/{f}').read()
    if s.count(a)<1: return k,'NOTFOUND',a[:60]
    d=f'/tmp/w5/n/mu/{k}'; shutil.rmtree(d,ignore_errors=True); shutil.copytree(S,d); open(f'{d}/{f}','w').write(s.replace(a,b,1))
    c=f'cd /tmp/w5/n; '
    T='/tmp/w5/n/mt'
    r=subprocess.run(f'for t in test_ses test_dsn_board test_dsn_rules; do clang -std=c11 -O1 -D_GNU_SOURCE -I{d} -I/tmp/rv/src/engine/include -I/tmp/w5/n/build/generated -w /tmp/rv/src/engine/tests/$t.c {d}/dsn_*.c {d}/ses_*.c /tmp/w5/n/obj/lib.a -lm -lpthread -o {d}/$t || exit 9; done; cd /tmp/rv/src; {d}/test_ses fixtures/router >{d}/o1 2>&1; a=$?; timeout 60 {d}/test_dsn_board > {d}/o2 2>&1; b=$?; timeout 60 {d}/test_dsn_rules > {d}/o3 2>&1; echo $a $b $?',shell=True,capture_output=True,text=True)
    o=r.stdout.strip(); return k,'survived' if o=='0 0 0' else 'killed '+o+r.stderr[-200:],a[:80]
os.makedirs('/tmp/w5/n/mu',exist_ok=True)
with Pool(3) as p:
    for r in p.imap(run,range(len(M))): print(*r,flush=True)

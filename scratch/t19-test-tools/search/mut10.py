import subprocess,shutil,os,sys
from concurrent.futures import ThreadPoolExecutor
S=os.path.dirname(os.path.abspath(__file__)); R='/home/user/copperline'
M={
'fail_guard':('fab_result.c','if (!sure && cp_fab_search_ended(results, finding->check)) {','if (!sure && results == NULL) {'),
'outline_in_list':('fab_result.c','CP_FAB_COPPER, CP_FAB_OUTLINE, CP_FAB_OPENINGS,','CP_FAB_COPPER, CP_FAB_OPENINGS,'),
'connections_in_list':('fab_result.c','CP_FAB_DRILL, CP_FAB_CONNECTIONS,','CP_FAB_DRILL,'),
'origin_known':('fab_copper.c','(!work->grid.incomplete && (compared || !other))','(compared || !other)'),
'origin_best0':('fab_copper.c','(!work->grid.incomplete && (compared || !other))','(!work->grid.incomplete)'),
'no_saved':('fab_copper.c','        try_origin(&c, saved, &best);\n',''),
'no_corner_copper':('fab_copper.c','        try_origin(&c, corner_origin(&c), &best);\n','        (void)corner_origin;\n'),

'zones':('fab_copper.c','        if (polygon->layer == c->row && polygon->point_count > 0U) {','        if (polygon->layer == c->row && polygon->point_count > 999999U) {'),
'objects0':('fab_copper.c','(compared || !other)','(true)'),
'no_board_origin':('fab_align.c','if (cp_fab_drill_origin(align->work, &board)) {','if (cp_fab_drill_origin(align->work, &board) && align->ended) {'),
'no_tol_l':('fab_align.c','range.left -= (int64_t)CP_FAB_POSITION_NM;','range.left -= 0;'),
'no_tol_t':('fab_align.c','range.top += (int64_t)CP_FAB_POSITION_NM;','range.top += 0;'),
'no_short':('fab_align.c',"(full[len] == '\\0' && len > 0U &&",'(len > 0U &&'),
'no_names':('fab_align.c','object->part != 0U && object->pin != 0U) {','object->part != 0U && object->pin != 0U && i == 0U) {'),
'no_sort':('fab_align.c','&& key_at(work, at - gap) > key','&& key_at(work, at - gap) > key + UINT32_MAX'),
'certain_pads':('fab_align.c','most(misses->pads + misses->aside, align->pads.used));\n}\n\n/* An origin that','most(misses->pads, align->pads.used));\n}\n\n/* An origin that'),
'given_not':('fab_align.c','(given && most(misses->pads','(given && align == NULL && most(misses->pads'),
'no_sample':('fab_align.c','!given && !sample_agrees(align, true, origin) && !sample_agrees(align, false, origin)','!given && align == NULL'),
'sample_holes_only':('fab_align.c',' && !sample_agrees(align, false, origin)',''),
'no_budget':('fab_align.c','ALIGN_STEPS = 100000000','ALIGN_STEPS = 1000000000'),
'no_corners':('fab_align.c','    try_corners(align, true);\n','\n'),
'no_corners2':('fab_align.c','    try_corners(align, false);\n','\n'),
'no_boxes':('fab_align.c','        if (can_try(align)) {\n            try_boxes','        if (align->ended) {\n            try_boxes'),
'no_try_names':('fab_align.c','        try_names(align, &points[align->pads.points[i]]);','        (void)try_names;'),
'no_places_h':('fab_align.c','try_places(align, &points[align->holes.points[i]], true);','(void)points;'),
'no_places_p':('fab_align.c','try_places(align, &points[align->pads.points[i]], false);','(void)points;'),
'one_anchor':('fab_align.c','ALIGN_TRIES = 8','ALIGN_TRIES = 1'),
'bottom':('fab_align.c','    if (work->layer_count > 1U) {','    if (work->layer_count > 99U) {'),
'no_mean':('fab_align.c','    if (count > 0) {','    if (count > INT32_MAX) {'),
'no_least':('fab_align.c','if (total(misses) > least) {','if (total(misses) > least && align->ended) {'),
'no_priority':('fab_align.c','if (prior && align->work->has_board && align->pads.used == 0U) {','if (prior && align->ended) {'),
'tie_rule':('fab_align.c','(!prior && misses->aside','(misses->aside'),
'radius1':('fab_align.c','shape->box.left - shape->radius','shape->box.left'),
'radius2':('fab_align.c','shape->box.top + shape->radius','shape->box.top'),
'plating':('fab_align.c','align->drilled[point->plated ? 1 : 0]','work->drills.count > 0U'),
'no_count':('fab_align.c','    cp_fab_count_holes(work);\n',''),
'drilled_pads':('fab_align.c','return point->drill > 0 ? (bool)(first_name(work, point) < work->pad_name_count)','return point->drill > 0 ? false'),
'leave_foreign':('fab_align.c','(align.possible && !other_holes(&align))','align.possible'),
'leave_all':('fab_align.c','(align.possible && !other_holes(&align))','!other_holes(&align)'),
'no_leave':('fab_align.c','        leave_netlist(work, (bool)(align.ended && !align.possible));\n','        (void)leave_netlist;\n'),
'ended_named':('fab_align.c','(align.ended && !align.named)','align.ended'),
'ended_never':('fab_align.c','(align.ended && !align.named)','false'),
'stop_early':('fab_align.c','                       && total(&align->misses) == 0U);','                       );'),
'no_uncertain':('fab_align.c','(!exact && align->rival <','(!exact && align->ended && align->rival <'),
'exact_none':('fab_align.c','(!exact && align->rival <','(align->rival <'),
'exact_holes':('fab_align.c','(align->given && certain(align, &align->misses))','false'),
'dup_names':('fab_align.c','found == 1U ? kept','found >= 1U ? kept'),
'uniq_only':('fab_align.c','&& found < 2U\n','&& found < 1U\n'),
'mean_always':('fab_align.c','counted && total(&misses) <= total(&align->misses) ? mean','counted || !counted ? mean'),
'large':('fab_holes.c','(large || cp_fab','(cp_fab'),
'large2':('fab_holes.c','\n                        && hole->diameter >= (int32_t)CP_FAB_NETLIST_HOLE_NM);',');'),
}
def one(n):
    f,a,b=M[n]; d=f'{S}/m10/{n}'
    os.makedirs(d,exist_ok=True)
    subprocess.run(['cp','-r',R+'/engine',R+'/profiles',R+'/fixtures',d],check=True)
    p=f'{d}/engine/src/{f}'; t=open(p).read(); assert t.count(a)==1,(n,t.count(a)); open(p,'w').write(t.replace(a,b))
    inc=['-Iengine/include','-Iengine/src',f'-I{S}/b/generated']
    # the other objects come from the library of the release build
    c=subprocess.run(['cc','-std=c11','-O2','-D_POSIX_C_SOURCE=200809L',*inc,'engine/tests/test_fab_check.c',f'engine/src/{f}',LIB,'-lm','-lpthread','-o','t'],cwd=d,capture_output=True,text=True)
    if c.returncode: return n,'BUILD '+c.stderr[-600:]
    c=subprocess.run(['cc','-std=c11','-O2','-D_POSIX_C_SOURCE=200809L',*inc,'engine/src/main.c',f'engine/src/{f}',LIB,'-lm','-lpthread','-o','cli'],cwd=d,capture_output=True,text=True)
    if c.returncode: return n,'BUILD2 '+c.stderr[-600:]
    os.makedirs(d+'/w',exist_ok=True)
    q=subprocess.run(['cmake',f'-DCLI={d}/cli',f'-DFIXTURES={d}/fixtures',f'-DSOURCE_DIR={d}',f'-DSCRIPTS={d}/engine/tests',f'-DWORK={d}/w','-P',d+'/engine/tests/case_fab_round.cmake'],capture_output=True,text=True)
    r=subprocess.run(['./t','fixtures/fab','profiles'],cwd=d,capture_output=True,text=True)
    L=r.stdout.splitlines(); return n,('KILLED ' if r.returncode else 'ALIVE ')+('ROUND-KILLED ' if q.returncode else '')+(L[-1])+'\n   '+'\n   '.join(sorted({x[:170] for x in L[:-1]})[:5])
import glob
LIB=glob.glob(S+'/b/**/libcopperline_core.a',recursive=True)[0]
names=sys.argv[1:] or list(M)
with ThreadPoolExecutor(4) as e:
    for n,r in e.map(one,names): print(n,r)

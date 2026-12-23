import subprocess,sys
W='/path/to/work/review-c'
M=[
('ring: only ends','gerber_grid.c','for (int i = 1; i < (int)RING_PARTS && ring > least; ++i) {','for (int i = 1; i < 0; ++i) {',['unit','faults']),
('roundrect not joined','gerber_macro.c','    join_round_corners(store, first);\n','    (void)join_round_corners;\n',['unit','faults','pads']),
('macro newline','gerber_macro.c',"if (c == '\\n' || c == '\\r') {","if (c == '\\v') {",['faults','unit']),
('tie part any','fab_connect.c','                  || tie_part(work, a->part) || tie_part(work, b->part));','                  || work->tie_part_count > 0U || tie_part(work, a->part));',['faults','round']),
('no step limit reported','gerber_grid.c','        grid->incomplete = true;\n        return false;\n    }\n    grid->steps += steps;','        return false;\n    }\n    grid->steps += steps;',['faults','unit']),
('hits cap silent','gerber_grid.c','    if (hits->count >= (size_t)CP_GERBER_MAX_HITS) {\n        grid->incomplete = true;','    if (hits->count >= (size_t)CP_GERBER_MAX_HITS) {',['unit','faults']),
('drills missing sizes','fab_limits.c','    if (!work->drills_ready) {\n        for (size_t i = (size_t)CP_FAB_HOLE_SIZE','    if (false) {\n        for (size_t i = (size_t)CP_FAB_HOLE_SIZE',['faults']),
('drills missing spacing','fab_spacing.c','    if (!work->drills_ready) {\n        block_holes(work);','    if (false) {\n        block_holes(work);',['faults']),
('drills missing pairs','fab_limits.c','        if (!work->drills_ready) {\n            cp_fab_block(&work->results, check','        if (false) {\n            cp_fab_block(&work->results, check',['faults']),
('drills missing check drill','fab_holes.c','    if (!work->drills_ready) {\n        cp_fab_block(&work->results, CP_FAB_DRILL','    if (false) {\n        cp_fab_block(&work->results, CP_FAB_DRILL',['faults']),
('drill span','fab_package.c','(!span.plated && !complete)','(false && !complete)',['faults','board']),
('drill span top','fab_package.c','(size_t)span.to > work->layer_count || ','',['faults','board','package']),
('via pads','fab_limits.c','if (work->drills.holes[i].via && work->results','if (false && work->results',['faults']),
('npth in pad','fab_spacing.c','(bool)(bare && ring >= 0.0)','(bool)((bare || true) && ring >= 0.0)',['faults']),
('legend area','fab_spacing.c','            opening_inside(work, silk, (uint32_t)i);','            (void)opening_inside;',['faults']),
('legend inside','fab_spacing.c','            legend_inside(work, mask, (uint32_t)i);','            (void)legend_inside;',['faults','package','profile']),
('missing points','fab_connect.c','    missing_points(work, &work->layers[0]);\n','',['faults','board']),
('missing points bottom','fab_connect.c','        missing_points(work, &work->layers[work->layer_count - 1U]);\n','        (void)0;\n',['faults','board','pads']),
('point net','fab_connect.c','            check_point_net(work, point, work->hits.objects[j]);','            (void)check_point_net;',['faults','board']),
('exact joints','fab_outline.c','joints != 2U && exact != 2U','joints != 2U',['faults']),
('opening missing','fab_openings.c','        if (!find_opening(side, at)) {','        if (!find_opening(side, at) && false) {',['pads','board']),
('opening extra','fab_openings.c','object->kind == CP_GERBER_FLASH && !work->matched[i]','false',['pads','board']),
('uses paste file','fab_openings.c','        if (side->layer->file == (size_t)CP_FAB_MAX_FILES\n            &&','        if (false\n            &&',['pads']),
('legend pos','fab_openings.c','    if (lines > 0U && !found) {','    if (false) {',['pads','board']),
('same_box','fab_pads.c','CP_GERBER_FLASH || !same_box(&pair)','CP_GERBER_FLASH || (false && !same_box(&pair))',['pads']),
('corner','fab_pads.c','on_edge(pair, middles[i]) && same_corner(pair, signs[i], names[i])','on_edge(pair, middles[i]) && (true || same_corner(pair, signs[i], names[i]))',['pads']),
('trapezoid','fab_pads.c','CP_BOARD_OUTLINE_TRAPEZOID ? same_trapezoid(&pair)','CP_BOARD_OUTLINE_TRAPEZOID ? (true || same_trapezoid(&pair))',['pads']),
('custom','fab_pads.c','        return same_custom(&pair);','        return true || same_custom(&pair);',['pads','board']),
('pad net','fab_copper.c','            check_net(c, object, pad->net, pad->position);','            (void)0;',['board']),
('track net','fab_copper.c','            check_net(c, object, track->net_name, track->start);','            (void)0;',['board']),
('zone net','fab_copper.c','            check_net(c, object, zone->net_name, first);','            (void)0;',['board']),
('not fitted pos','fab_place.c','    if (!in_file(part)) {','    if (false) {',['pads','board']),
('not fitted bom','fab_place.c','row < work->bought_count && !wanted','false',['pads','board']),
('part value','fab_place.c','    if (!same_values(work, part, placed->value, placed->footprint)) {','    if (false) {',['board']),
('bom value','fab_place.c','row < work->bought_count && wanted\n        && !same_values','false\n        && !same_values',['board']),
('drawings','fab_copper.c','    if (c->drawings) {\n        cp_fab_block','    if (false) {\n        cp_fab_block',['board']),
('unmeasured','fab_copper.c','    if (board->unmeasured_copper > 0U) {','    if (false) {',['board']),
('job rows','fab_package.c','row > 0U && row != work->stack.layers','false',['board','documents','package']),
('job layers','fab_package.c','layers > 0U && layers < (uint32_t)work->layer_count','false && layers > 0U',['board','package']),
('job mixed','fab_package.c','work->stack.mixed || *known != thickness','work->stack.mixed',['board','profile']),
('job thick','fab_package.c','work->thickness > 0 && !cp_fab_board_thickness(work)','false',['board']),
('start of file','fab_files.c','cp_platform_file_close(&handle) && ok && right','cp_platform_file_close(&handle) && ok && (right || true)',['board','documents']),
('gerber drill','fab_files.c','        || begins(file->function, "Plated") || begins(file->function, "NonPlated"));',');',['board']),
('unknown fn','fab_files.c',"(bool)(file->function[0] == '\\0' || ","(bool)(",['board','package']),
('record twice','fab_package.c','    if (listed[file]) {','    if (false) {',['board']),
('record role','fab_package.c','!cp_text_is(cp_fab_role_name(work->files.files[file].role), role)','false',['board']),
('record hex','fab_package.c','!cp_is_hex(hash, 64U, 64U)','false',['board']),
('record noboard','fab_package.c','        cp_fab_block(&work->results, CP_FAB_RECORD, CP_FAB_MISSING_INPUT, "--board");','        (void)0;',['board']),
('digest assembler','fab_rotation.c','    hash_line(&hash, assembler);\n','    (void)assembler;\n',['rotation']),
('two pins','fab_rotation.c','return (bool)(found == 1U);','return (bool)(found >= 1U);',['rotation']),
('corrected again','fab_parts.c','cp_fab_column(&work->header, "Designator", "Designator") < work->header.count','false',['rotation']),
('same date start','fab_same.c','starts_with(line + start, len - start, dates[i])','starts_with(line + start, len - start, dates[i]) || starts_with(line, len, "X")',['rotation']),
('same crlf','fab_same.c','    while (start < len && (line','    while (start < len && (line',['rotation']),
('region','gerber_read.c','        if (r->region) {\n            return bad(r, "A region starts','        if (false) {\n            return bad(r, "A region starts',['unit']),
]
sel=sys.argv[1:]; a,b=int(sel[0]),int(sel[1])
for name,f,o,n,tests in M[a:b]:
    p=W+'/src/engine/src/'+f; s=open(p).read()
    if o not in s: print('NOMATCH',name); continue
    open(p,'w').write(s.replace(o,n,1))
    try:
        r=subprocess.run(['ninja','-C',W+'/mb','copperline','copperline-fab-tests'],capture_output=True,text=True)
        if r.returncode: print('BUILD',name,[l for l in r.stdout.split('\n') if 'error' in l][:2]); continue
        r=subprocess.run([W+'/reg.sh',*tests],capture_output=True,text=True).stdout
        killed=[l for l in r.split('\n') if l and ' rc=0' not in l]
        print('killed  ' if killed else 'SURVIVED',name,tests,'' if not killed else killed[0].split(' ')[0])
    finally: open(p,'w').write(s)

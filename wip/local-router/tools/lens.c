#define main main_x
#include "test_route_random.c"
#undef main
int main(void){ for (uint64_t s=1;s<=400;++s){ make_board(s); route_board(); printf("%d %d %d %d %d %lld\n",(int)s,(int)board.outcome,(int)board.result.reason,board.result.missing,board.result.via_count,(long long)board.result.length);} return 0;}

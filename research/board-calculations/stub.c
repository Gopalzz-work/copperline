#include <stdbool.h>
bool cp_platform_is_path_separator(char c); bool cp_platform_is_path_separator(char c){ return c=='/'||c=='\\'; }

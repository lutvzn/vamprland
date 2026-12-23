// Blood only takes include directories from a few system folders, and this file is in none of them.
#if __has_include("/usr/lib64/glib-2.0/include/glibconfig.h")
#include "/usr/lib64/glib-2.0/include/glibconfig.h"
#else
#include "/usr/lib/glib-2.0/include/glibconfig.h"
#endif

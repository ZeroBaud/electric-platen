/* What the checks use and Windows spells in another way. Nothing on other systems. */
#ifdef _WIN32
#include <direct.h>
#include <stdlib.h>
#define setenv(name, value, replace) _putenv_s(name, value)
#define mkdir(path, mode) _mkdir(path)
#endif

/* true - do nothing, successfully. */
#include "sfu.h"
#include <string.h>
int main(int argc, char **argv)
{
    sfu_init("true");
    if (argc == 2 && strcmp(argv[1], "--help") == 0) { puts("Usage: true\nExit with status 0."); return sfu_finish(0); }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) { puts("true (sandflea apps) 0.1.0"); return sfu_finish(0); }
    return 0;
}

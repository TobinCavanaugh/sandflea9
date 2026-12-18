/* false - do nothing, unsuccessfully (exit status 1).
 * Note: sandflea's shell currently shows any nonzero exit as
 * "WASM: Call error: proc_exit". */
#include "sfu.h"
#include <string.h>
int main(int argc, char **argv)
{
    sfu_init("false");
    if (argc == 2 && strcmp(argv[1], "--help") == 0) { puts("Usage: false\nExit with status 1."); fflush(stdout); }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) { puts("false (sandflea apps) 0.1.0"); fflush(stdout); }
    return 1;
}

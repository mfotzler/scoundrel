/* main.c - the entry point. Boot the port, run it, and never return.

   The rules are in src/game (byte-identical to the SNES port's), the screens in src/ui/gg/screen.c,
   what a button does in src/ui/gg/play.c, the layout contract in src/ui/gg/gg_layout.h, and the
   silicon in gg_runtime.c plus src/ui/gg/ui.c. Only those last two touch hardware, and only they
   include the runtime's headers - which is what lets the host suite compile everything else against
   a recorder.
*/

#include "src/ui/gg/ui.h"

int main(void)
{
    ui_run();
    return 0;
}

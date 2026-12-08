/* main.c - the entry point. Boot the port, run it, and never return.
 *
 * The rules are in src/game (byte-identical to the SNES port's), the screens in src/ui/gb/
 * screen.c, what a button does in src/ui/gb/play.c, and the silicon in src/ui/gb/ui.c. Only that
 * last file touches hardware, and only it includes the runtime's headers.
 */

#include "src/ui/gb/ui.h"

int main(void)
{
    ui_run();
    return 0;
}

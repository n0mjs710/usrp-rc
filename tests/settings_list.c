/* Prints the settings table, "section.key<TAB>default", for tests/settings_check.py. */
#include "../src/config.h"

#include <stdio.h>

int main(void)
{
    const char *section, *def, *key;
    for (size_t i = 0; (key = config_setting(i, &section, &def)); i++)
        printf("%s%s%s\t%s\n", section, section[0] ? "." : "", key, def ? def : "");
    return 0;
}

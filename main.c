#include <stdbool.h>
#include <stdio.h>

static const char *watering_decision(bool soil_dry, bool rain_soon)
{
    if (!soil_dry)
        return "WAIT - soil is moist";

    if (rain_soon)
        return "WAIT - rain is expected soon";

    return "WOULD WATER - soil is dry and no rain is expected soon";
}

int main(void)
{
    puts(watering_decision(false, false));
    puts(watering_decision(true, false));
    puts(watering_decision(true, true));
    return 0;
}
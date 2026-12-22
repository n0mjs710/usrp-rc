#pragma once

/* The stock voice clips that speak a number from 0 to 19, the one list of them. Larger
 * numbers are built from these, TENS and HUNDRED (message.c). */
static const char *const NUMBER_CLIPS[20] = {
    "ZERO", "ONE", "TWO", "THREE", "FOUR", "FIVE", "SIX", "SEVEN", "EIGHT", "NINE",
    "TEN", "ELEVEN", "TWELVE", "THIRTEEN", "FOURTEEN", "FIFTEEN", "SIXTEEN",
    "SEVENTEEN", "EIGHTEEN", "NINETEEN",
};

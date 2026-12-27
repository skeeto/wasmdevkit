// A library's, by where it is, for visits.cpp.
#pragma once

template<typename T>
static T emptied(T n)
{
    while (n > 0) {                             //@4
        n--;                                    //@3
    }
    do {
        n++;                                    //@5
    } while (n < 5);                            //@5
    return n;
}

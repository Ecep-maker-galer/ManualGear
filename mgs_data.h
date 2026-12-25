#pragma once
// Data gigi per model. Jumlah gigi adalah PENDEKATAN desain (kendaraan GTA fiktif),
// kecuali contoh yang Anda berikan. Bisa ditimpa di .ini bagian [Gears]: <ID>=<gigi>
enum MgsClass { MGS_SLOW = 0, MGS_NORMAL = 1, MGS_FAST = 2 };
struct MgsSpec { int gears; MgsClass cls; bool reverse; bool engine; bool heavy; };

template<int N> static bool MgsIn(int m, const int (&a)[N])
{ for (int i = 0; i < N; ++i) if (a[i] == m) return true; return false; }

static MgsSpec MgsGetSpec(int m)
{
    // Tanpa transmisi: BMX, sepeda, heli, pesawat, kapal, trailer, kereta, RC, Vortex
    static const int none[] = {481,509, 417,425,447,469,487,488,497,548,563,
        460,476,511,512,513,519,520,553,577,592,593, 430,446,452,453,454,472,473,484,493,595,
        435,450,584,591,606,607,608,610,611, 449,537,538,569,570,590, 441,464,465,501,564,594, 539};
    static const int bikes[]  = {448,461,462,463,468,521,522,523,581,586};
    static const int sport[]  = {411,415,429,451,477,480,494,502,503,506,541,558,559,560,562,565};
    static const int cheap[]  = {401,404,410,418,422,436,478,479,542,543,546,549,600,605};
    static const int heavy[]  = {403,406,407,408,414,427,428,431,432,433,437,443,455,456,486,498,
        499,514,515,524,532,544,578,609};

    MgsSpec s = {5, MGS_NORMAL, true, true, MgsIn(m, heavy)};
    if (MgsIn(m, none))  { s.gears = 0; return s; }
    if (s.heavy) s.cls = MGS_SLOW;
    if (MgsIn(m, sport)) { s.gears = 6; s.cls = MGS_FAST; }
    if (MgsIn(m, cheap)) { s.gears = 4; s.cls = MGS_SLOW; }
    if (MgsIn(m, bikes)) { s.gears = 4; s.reverse = false; }
    switch (m)
    {
        case 510: s.gears = 3;  s.reverse = false; s.engine = false; break; // Mountain bike
        case 522: s.gears = 6;  s.cls = MGS_FAST; break;                   // NRG-500
        case 521: case 581: s.gears = 5; s.cls = MGS_FAST; break;          // FCR-900, BF-400
        case 463: case 468: case 523: s.gears = 5; break;                  // Freeway, Sanchez, HPV
        case 515: s.gears = 12; break;                                     // Roadtrain (asli 18)
        case 403: case 443: case 514: case 524: s.gears = 8; break;        // truk trailer/berat
        case 406: case 431: s.gears = 7; break;                            // Dumper, Bus
        case 408: case 433: case 437: case 455: case 578: s.gears = 6; break; // Coach, truk
        case 423: case 498: case 588: case 609: case 432: s.gears = 4; s.cls = MGS_SLOW; break;
        case 531: s.gears = 4; s.cls = MGS_SLOW; s.heavy = true; break;    // Tractor
        case 444: case 486: case 532: case 556: case 557: case 572: case 583:
            s.gears = 3; s.cls = MGS_SLOW; break;
        case 457: case 485: case 530: case 571: case 574: s.gears = 2; s.cls = MGS_SLOW; break;
    }
    return s;
}

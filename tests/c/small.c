/* oracle: host cc, cc. Many small functions with long names, but with ~~ in front of them not longer than the 32 characters of as.
   k2 keeps each one for its calls in a table of libtmpmem, which needs its file in /tmp (docs/tmpmem.md). Before, the memory of
   k2 on 2.11BSD had no room for them. */
#include <stdio.h>

int a_small_function_with_nr_000(x) int x; { return x * 2 + 0; }
int a_small_function_with_nr_001(x) int x; { return x * 3 + 1; }
int a_small_function_with_nr_002(x) int x; { return x * 4 + 2; }
int a_small_function_with_nr_003(x) int x; { return x * 5 + 3; }
int a_small_function_with_nr_004(x) int x; { return x * 6 + 4; }
int a_small_function_with_nr_005(x) int x; { return x * 7 + 5; }
int a_small_function_with_nr_006(x) int x; { return x * 8 + 6; }
int a_small_function_with_nr_007(x) int x; { return x * 2 + 7; }
int a_small_function_with_nr_008(x) int x; { return x * 3 + 8; }
int a_small_function_with_nr_009(x) int x; { return x * 4 + 9; }
int a_small_function_with_nr_010(x) int x; { return x * 5 + 10; }
int a_small_function_with_nr_011(x) int x; { return x * 6 + 11; }
int a_small_function_with_nr_012(x) int x; { return x * 7 + 12; }
int a_small_function_with_nr_013(x) int x; { return x * 8 + 13; }
int a_small_function_with_nr_014(x) int x; { return x * 2 + 14; }
int a_small_function_with_nr_015(x) int x; { return x * 3 + 15; }
int a_small_function_with_nr_016(x) int x; { return x * 4 + 16; }
int a_small_function_with_nr_017(x) int x; { return x * 5 + 17; }
int a_small_function_with_nr_018(x) int x; { return x * 6 + 18; }
int a_small_function_with_nr_019(x) int x; { return x * 7 + 19; }
int a_small_function_with_nr_020(x) int x; { return x * 8 + 20; }
int a_small_function_with_nr_021(x) int x; { return x * 2 + 21; }
int a_small_function_with_nr_022(x) int x; { return x * 3 + 22; }
int a_small_function_with_nr_023(x) int x; { return x * 4 + 23; }
int a_small_function_with_nr_024(x) int x; { return x * 5 + 24; }
int a_small_function_with_nr_025(x) int x; { return x * 6 + 25; }
int a_small_function_with_nr_026(x) int x; { return x * 7 + 26; }
int a_small_function_with_nr_027(x) int x; { return x * 8 + 27; }
int a_small_function_with_nr_028(x) int x; { return x * 2 + 28; }
int a_small_function_with_nr_029(x) int x; { return x * 3 + 29; }
int a_small_function_with_nr_030(x) int x; { return x * 4 + 30; }
int a_small_function_with_nr_031(x) int x; { return x * 5 + 31; }
int a_small_function_with_nr_032(x) int x; { return x * 6 + 32; }
int a_small_function_with_nr_033(x) int x; { return x * 7 + 33; }
int a_small_function_with_nr_034(x) int x; { return x * 8 + 34; }
int a_small_function_with_nr_035(x) int x; { return x * 2 + 35; }
int a_small_function_with_nr_036(x) int x; { return x * 3 + 36; }
int a_small_function_with_nr_037(x) int x; { return x * 4 + 37; }
int a_small_function_with_nr_038(x) int x; { return x * 5 + 38; }
int a_small_function_with_nr_039(x) int x; { return x * 6 + 39; }
int a_small_function_with_nr_040(x) int x; { return x * 7 + 40; }
int a_small_function_with_nr_041(x) int x; { return x * 8 + 41; }
int a_small_function_with_nr_042(x) int x; { return x * 2 + 42; }
int a_small_function_with_nr_043(x) int x; { return x * 3 + 43; }
int a_small_function_with_nr_044(x) int x; { return x * 4 + 44; }
int a_small_function_with_nr_045(x) int x; { return x * 5 + 45; }
int a_small_function_with_nr_046(x) int x; { return x * 6 + 46; }
int a_small_function_with_nr_047(x) int x; { return x * 7 + 47; }
int a_small_function_with_nr_048(x) int x; { return x * 8 + 48; }
int a_small_function_with_nr_049(x) int x; { return x * 2 + 49; }
int a_small_function_with_nr_050(x) int x; { return x * 3 + 50; }
int a_small_function_with_nr_051(x) int x; { return x * 4 + 51; }
int a_small_function_with_nr_052(x) int x; { return x * 5 + 52; }
int a_small_function_with_nr_053(x) int x; { return x * 6 + 53; }
int a_small_function_with_nr_054(x) int x; { return x * 7 + 54; }
int a_small_function_with_nr_055(x) int x; { return x * 8 + 55; }
int a_small_function_with_nr_056(x) int x; { return x * 2 + 56; }
int a_small_function_with_nr_057(x) int x; { return x * 3 + 57; }
int a_small_function_with_nr_058(x) int x; { return x * 4 + 58; }
int a_small_function_with_nr_059(x) int x; { return x * 5 + 59; }
int a_small_function_with_nr_060(x) int x; { return x * 6 + 60; }
int a_small_function_with_nr_061(x) int x; { return x * 7 + 61; }
int a_small_function_with_nr_062(x) int x; { return x * 8 + 62; }
int a_small_function_with_nr_063(x) int x; { return x * 2 + 63; }
int a_small_function_with_nr_064(x) int x; { return x * 3 + 64; }
int a_small_function_with_nr_065(x) int x; { return x * 4 + 65; }
int a_small_function_with_nr_066(x) int x; { return x * 5 + 66; }
int a_small_function_with_nr_067(x) int x; { return x * 6 + 67; }
int a_small_function_with_nr_068(x) int x; { return x * 7 + 68; }
int a_small_function_with_nr_069(x) int x; { return x * 8 + 69; }
int a_small_function_with_nr_070(x) int x; { return x * 2 + 70; }
int a_small_function_with_nr_071(x) int x; { return x * 3 + 71; }
int a_small_function_with_nr_072(x) int x; { return x * 4 + 72; }
int a_small_function_with_nr_073(x) int x; { return x * 5 + 73; }
int a_small_function_with_nr_074(x) int x; { return x * 6 + 74; }
int a_small_function_with_nr_075(x) int x; { return x * 7 + 75; }
int a_small_function_with_nr_076(x) int x; { return x * 8 + 76; }
int a_small_function_with_nr_077(x) int x; { return x * 2 + 77; }
int a_small_function_with_nr_078(x) int x; { return x * 3 + 78; }
int a_small_function_with_nr_079(x) int x; { return x * 4 + 79; }
int a_small_function_with_nr_080(x) int x; { return x * 5 + 80; }
int a_small_function_with_nr_081(x) int x; { return x * 6 + 81; }
int a_small_function_with_nr_082(x) int x; { return x * 7 + 82; }
int a_small_function_with_nr_083(x) int x; { return x * 8 + 83; }
int a_small_function_with_nr_084(x) int x; { return x * 2 + 84; }
int a_small_function_with_nr_085(x) int x; { return x * 3 + 85; }
int a_small_function_with_nr_086(x) int x; { return x * 4 + 86; }
int a_small_function_with_nr_087(x) int x; { return x * 5 + 87; }
int a_small_function_with_nr_088(x) int x; { return x * 6 + 88; }
int a_small_function_with_nr_089(x) int x; { return x * 7 + 89; }
int a_small_function_with_nr_090(x) int x; { return x * 8 + 90; }
int a_small_function_with_nr_091(x) int x; { return x * 2 + 91; }
int a_small_function_with_nr_092(x) int x; { return x * 3 + 92; }
int a_small_function_with_nr_093(x) int x; { return x * 4 + 93; }
int a_small_function_with_nr_094(x) int x; { return x * 5 + 94; }
int a_small_function_with_nr_095(x) int x; { return x * 6 + 95; }
int a_small_function_with_nr_096(x) int x; { return x * 7 + 96; }
int a_small_function_with_nr_097(x) int x; { return x * 8 + 97; }
int a_small_function_with_nr_098(x) int x; { return x * 2 + 98; }
int a_small_function_with_nr_099(x) int x; { return x * 3 + 99; }
int a_small_function_with_nr_100(x) int x; { return x * 4 + 100; }
int a_small_function_with_nr_101(x) int x; { return x * 5 + 101; }
int a_small_function_with_nr_102(x) int x; { return x * 6 + 102; }
int a_small_function_with_nr_103(x) int x; { return x * 7 + 103; }
int a_small_function_with_nr_104(x) int x; { return x * 8 + 104; }
int a_small_function_with_nr_105(x) int x; { return x * 2 + 105; }
int a_small_function_with_nr_106(x) int x; { return x * 3 + 106; }
int a_small_function_with_nr_107(x) int x; { return x * 4 + 107; }
int a_small_function_with_nr_108(x) int x; { return x * 5 + 108; }
int a_small_function_with_nr_109(x) int x; { return x * 6 + 109; }
int a_small_function_with_nr_110(x) int x; { return x * 7 + 110; }
int a_small_function_with_nr_111(x) int x; { return x * 8 + 111; }
int a_small_function_with_nr_112(x) int x; { return x * 2 + 112; }
int a_small_function_with_nr_113(x) int x; { return x * 3 + 113; }
int a_small_function_with_nr_114(x) int x; { return x * 4 + 114; }
int a_small_function_with_nr_115(x) int x; { return x * 5 + 115; }
int a_small_function_with_nr_116(x) int x; { return x * 6 + 116; }
int a_small_function_with_nr_117(x) int x; { return x * 7 + 117; }
int a_small_function_with_nr_118(x) int x; { return x * 8 + 118; }
int a_small_function_with_nr_119(x) int x; { return x * 2 + 119; }
int a_small_function_with_nr_120(x) int x; { return x * 3 + 120; }
int a_small_function_with_nr_121(x) int x; { return x * 4 + 121; }
int a_small_function_with_nr_122(x) int x; { return x * 5 + 122; }
int a_small_function_with_nr_123(x) int x; { return x * 6 + 123; }
int a_small_function_with_nr_124(x) int x; { return x * 7 + 124; }
int a_small_function_with_nr_125(x) int x; { return x * 8 + 125; }
int a_small_function_with_nr_126(x) int x; { return x * 2 + 126; }
int a_small_function_with_nr_127(x) int x; { return x * 3 + 127; }
int a_small_function_with_nr_128(x) int x; { return x * 4 + 128; }
int a_small_function_with_nr_129(x) int x; { return x * 5 + 129; }
int a_small_function_with_nr_130(x) int x; { return x * 6 + 130; }
int a_small_function_with_nr_131(x) int x; { return x * 7 + 131; }
int a_small_function_with_nr_132(x) int x; { return x * 8 + 132; }
int a_small_function_with_nr_133(x) int x; { return x * 2 + 133; }
int a_small_function_with_nr_134(x) int x; { return x * 3 + 134; }
int a_small_function_with_nr_135(x) int x; { return x * 4 + 135; }
int a_small_function_with_nr_136(x) int x; { return x * 5 + 136; }
int a_small_function_with_nr_137(x) int x; { return x * 6 + 137; }
int a_small_function_with_nr_138(x) int x; { return x * 7 + 138; }
int a_small_function_with_nr_139(x) int x; { return x * 8 + 139; }
int a_small_function_with_nr_140(x) int x; { return x * 2 + 140; }
int a_small_function_with_nr_141(x) int x; { return x * 3 + 141; }
int a_small_function_with_nr_142(x) int x; { return x * 4 + 142; }
int a_small_function_with_nr_143(x) int x; { return x * 5 + 143; }
int a_small_function_with_nr_144(x) int x; { return x * 6 + 144; }
int a_small_function_with_nr_145(x) int x; { return x * 7 + 145; }
int a_small_function_with_nr_146(x) int x; { return x * 8 + 146; }
int a_small_function_with_nr_147(x) int x; { return x * 2 + 147; }
int a_small_function_with_nr_148(x) int x; { return x * 3 + 148; }
int a_small_function_with_nr_149(x) int x; { return x * 4 + 149; }

long group_00(x) int x; { return (long)a_small_function_with_nr_000(x + 0) + a_small_function_with_nr_001(x + 1) + a_small_function_with_nr_002(x + 2) + a_small_function_with_nr_003(x + 3) + a_small_function_with_nr_004(x + 4) + a_small_function_with_nr_005(x + 5) + a_small_function_with_nr_006(x + 6) + a_small_function_with_nr_007(x + 7) + a_small_function_with_nr_008(x + 8) + a_small_function_with_nr_009(x + 9); }
long group_01(x) int x; { return (long)a_small_function_with_nr_010(x + 0) + a_small_function_with_nr_011(x + 1) + a_small_function_with_nr_012(x + 2) + a_small_function_with_nr_013(x + 3) + a_small_function_with_nr_014(x + 4) + a_small_function_with_nr_015(x + 5) + a_small_function_with_nr_016(x + 6) + a_small_function_with_nr_017(x + 7) + a_small_function_with_nr_018(x + 8) + a_small_function_with_nr_019(x + 9); }
long group_02(x) int x; { return (long)a_small_function_with_nr_020(x + 0) + a_small_function_with_nr_021(x + 1) + a_small_function_with_nr_022(x + 2) + a_small_function_with_nr_023(x + 3) + a_small_function_with_nr_024(x + 4) + a_small_function_with_nr_025(x + 5) + a_small_function_with_nr_026(x + 6) + a_small_function_with_nr_027(x + 7) + a_small_function_with_nr_028(x + 8) + a_small_function_with_nr_029(x + 9); }
long group_03(x) int x; { return (long)a_small_function_with_nr_030(x + 0) + a_small_function_with_nr_031(x + 1) + a_small_function_with_nr_032(x + 2) + a_small_function_with_nr_033(x + 3) + a_small_function_with_nr_034(x + 4) + a_small_function_with_nr_035(x + 5) + a_small_function_with_nr_036(x + 6) + a_small_function_with_nr_037(x + 7) + a_small_function_with_nr_038(x + 8) + a_small_function_with_nr_039(x + 9); }
long group_04(x) int x; { return (long)a_small_function_with_nr_040(x + 0) + a_small_function_with_nr_041(x + 1) + a_small_function_with_nr_042(x + 2) + a_small_function_with_nr_043(x + 3) + a_small_function_with_nr_044(x + 4) + a_small_function_with_nr_045(x + 5) + a_small_function_with_nr_046(x + 6) + a_small_function_with_nr_047(x + 7) + a_small_function_with_nr_048(x + 8) + a_small_function_with_nr_049(x + 9); }
long group_05(x) int x; { return (long)a_small_function_with_nr_050(x + 0) + a_small_function_with_nr_051(x + 1) + a_small_function_with_nr_052(x + 2) + a_small_function_with_nr_053(x + 3) + a_small_function_with_nr_054(x + 4) + a_small_function_with_nr_055(x + 5) + a_small_function_with_nr_056(x + 6) + a_small_function_with_nr_057(x + 7) + a_small_function_with_nr_058(x + 8) + a_small_function_with_nr_059(x + 9); }
long group_06(x) int x; { return (long)a_small_function_with_nr_060(x + 0) + a_small_function_with_nr_061(x + 1) + a_small_function_with_nr_062(x + 2) + a_small_function_with_nr_063(x + 3) + a_small_function_with_nr_064(x + 4) + a_small_function_with_nr_065(x + 5) + a_small_function_with_nr_066(x + 6) + a_small_function_with_nr_067(x + 7) + a_small_function_with_nr_068(x + 8) + a_small_function_with_nr_069(x + 9); }
long group_07(x) int x; { return (long)a_small_function_with_nr_070(x + 0) + a_small_function_with_nr_071(x + 1) + a_small_function_with_nr_072(x + 2) + a_small_function_with_nr_073(x + 3) + a_small_function_with_nr_074(x + 4) + a_small_function_with_nr_075(x + 5) + a_small_function_with_nr_076(x + 6) + a_small_function_with_nr_077(x + 7) + a_small_function_with_nr_078(x + 8) + a_small_function_with_nr_079(x + 9); }
long group_08(x) int x; { return (long)a_small_function_with_nr_080(x + 0) + a_small_function_with_nr_081(x + 1) + a_small_function_with_nr_082(x + 2) + a_small_function_with_nr_083(x + 3) + a_small_function_with_nr_084(x + 4) + a_small_function_with_nr_085(x + 5) + a_small_function_with_nr_086(x + 6) + a_small_function_with_nr_087(x + 7) + a_small_function_with_nr_088(x + 8) + a_small_function_with_nr_089(x + 9); }
long group_09(x) int x; { return (long)a_small_function_with_nr_090(x + 0) + a_small_function_with_nr_091(x + 1) + a_small_function_with_nr_092(x + 2) + a_small_function_with_nr_093(x + 3) + a_small_function_with_nr_094(x + 4) + a_small_function_with_nr_095(x + 5) + a_small_function_with_nr_096(x + 6) + a_small_function_with_nr_097(x + 7) + a_small_function_with_nr_098(x + 8) + a_small_function_with_nr_099(x + 9); }
long group_10(x) int x; { return (long)a_small_function_with_nr_100(x + 0) + a_small_function_with_nr_101(x + 1) + a_small_function_with_nr_102(x + 2) + a_small_function_with_nr_103(x + 3) + a_small_function_with_nr_104(x + 4) + a_small_function_with_nr_105(x + 5) + a_small_function_with_nr_106(x + 6) + a_small_function_with_nr_107(x + 7) + a_small_function_with_nr_108(x + 8) + a_small_function_with_nr_109(x + 9); }
long group_11(x) int x; { return (long)a_small_function_with_nr_110(x + 0) + a_small_function_with_nr_111(x + 1) + a_small_function_with_nr_112(x + 2) + a_small_function_with_nr_113(x + 3) + a_small_function_with_nr_114(x + 4) + a_small_function_with_nr_115(x + 5) + a_small_function_with_nr_116(x + 6) + a_small_function_with_nr_117(x + 7) + a_small_function_with_nr_118(x + 8) + a_small_function_with_nr_119(x + 9); }
long group_12(x) int x; { return (long)a_small_function_with_nr_120(x + 0) + a_small_function_with_nr_121(x + 1) + a_small_function_with_nr_122(x + 2) + a_small_function_with_nr_123(x + 3) + a_small_function_with_nr_124(x + 4) + a_small_function_with_nr_125(x + 5) + a_small_function_with_nr_126(x + 6) + a_small_function_with_nr_127(x + 7) + a_small_function_with_nr_128(x + 8) + a_small_function_with_nr_129(x + 9); }
long group_13(x) int x; { return (long)a_small_function_with_nr_130(x + 0) + a_small_function_with_nr_131(x + 1) + a_small_function_with_nr_132(x + 2) + a_small_function_with_nr_133(x + 3) + a_small_function_with_nr_134(x + 4) + a_small_function_with_nr_135(x + 5) + a_small_function_with_nr_136(x + 6) + a_small_function_with_nr_137(x + 7) + a_small_function_with_nr_138(x + 8) + a_small_function_with_nr_139(x + 9); }
long group_14(x) int x; { return (long)a_small_function_with_nr_140(x + 0) + a_small_function_with_nr_141(x + 1) + a_small_function_with_nr_142(x + 2) + a_small_function_with_nr_143(x + 3) + a_small_function_with_nr_144(x + 4) + a_small_function_with_nr_145(x + 5) + a_small_function_with_nr_146(x + 6) + a_small_function_with_nr_147(x + 7) + a_small_function_with_nr_148(x + 8) + a_small_function_with_nr_149(x + 9); }

int main() { long s = 0; int x;
	for (x = 0; x < 3; x++)
		s += group_00(x) + group_01(x) + group_02(x) + group_03(x) + group_04(x) + group_05(x) + group_06(x) + group_07(x) + group_08(x) + group_09(x) + group_10(x) + group_11(x) + group_12(x) + group_13(x) + group_14(x);
	printf("%ld\n", s); return 0; }

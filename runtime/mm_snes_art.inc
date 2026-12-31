/* The SNES style's own pictures (mm_draw.c), drawn for it: the DS game has none of these. 16 x 16, a letter a
 * colour (snes_ink). */
static const char *const snes_menu_art[] = {
    /* [0], the face, is the game's own (snes_picture) */
    [1] = /* ITEM on a crate, its lid and its foot */
    ".bcccccccccccyb.|bcyyoyyyoyyyyoOb|bywoOoooOoooOwRb|bbbbbbbbbbbbbbbb|OyyoyyyyoyyyoyOb|ynonnnonnynyyonO|ynOonOOnOOnnonnO|onOonOynnonOnonO|"
    "ynOonOonOOnOnOnO|onOOnOonOonOOOnO|onOonOOnnonOoonO|OoOOoOOoOOoOOOOO|bbbbbbbbbbbbbbbb|bcyyyoyyyyoyyoOb|bycOoooOooooOcRb|.bbbbbbbbbbbbbb.",
    [2] = /* TEC cut in a slab */
    "cccccccccccccccZ|ccccccCcccccCczZ|ccCcccccczcCcCzZ|ccccccccCcCcCCzZ|ckkkkkckkkCCkkzZ|ckkkkbZkZZZkkkZZ|cCZbkZkkkCkkZZZZ|cckkZZbkZZbkZCzZ|"
    "cCbkZCkZZCkkZCzZ|ckkZZCkkkCbkkCzZ|cbkZCCbkkZCkkZzZ|cCZZCCCZZZCCZZzZ|czCzCCCCCCZCCzzZ|cCCzCzCzCzCzzCzZ|czzzzzzzzzzzzzzZ|ZZZZZZZZZZZZZZZZ",
    [3] = /* three windows of a menu */
    "eeeeeeeeeeeeeeeK|ewwwwwwwwwwwwwgK|ewppppneppppnedK|ewpnnnngpnnnngdK|eenwwengnwenngdK|ewnnnnngnnnnngdK|eeneGnngnewGngdK|eeknknkgknknkgdK|"
    "eeegggggegggggdK|eeppppppppppnedK|eepynwwewwenngdK|eennnnnnnnnnngdK|eennnewwGnnnngdK|eeknknknknknkgdK|eddgggggggggggdK|gKKKKKKKKKKKKKKK",
    [4] = /* two arrows, one after the other */
    "....kkkkk...k...|..kkVccyyk.kok..|.kVcVVyyyykock..|kttVVkkkyooaak..|kcttkk..koaaak..|tttkk..kyaaaak..|tptk....kkkkkk..|ppkk..........kk|"
    "kkk..........kpp|...kkkkk....ktpt|..kaaaayk...kttt|..kaaaokk..ktttk|..kaaooykkkVVctk|..kaokyyyycVVVkk|..kokkkyycVVkkk.|...kk..kkkkkk...",
    [5] = /* a pen on a written page */
    ".............kgk|............kwGk|wccccccccccbbeGd|wcCcccCcccbcyob.|wcggGggcGbyObz..|wcccccccbyObcz..|wcgGggGbcObczz..|wcccccbyObczcz..|"
    "wcggGbyObczccz..|wCccbcsOczccCz..|wcGgcsbczccccz..|wckcbbczcccccz..|wkkkcczgGggcCz..|wdccczcccccccz..|wcccCccccCcCcz..|ZZZZZZZZZZZZZz..",
    [6] = /* Lavos, its shell and spikes before a red sky */
    "ccccccccccccccS.|crrrrrrkrrrrrrS.|crkrrrrkrrrrkrS.|cakkaakGkaakkaS.|caakkakGkakkaaS.|cyakGkkdkkGkayS.|cyykkkdkkdkkyyS.|ckykkkkkkkkkykS.|"
    "ckkkdkbbbkdkkkS.|cykkkbyoybkkkyS.|ckkdkbyqybkdkkS.|ckkkkkbRbkkkkkS.|ckkdkkkkkkkdkkS.|cOkOOkOkOkOOkOS.|SSSSSSSSSSSSSSS.|................",
};
static const char *const snes_set_art[] = {
    [0] = /* a sword */
    "CcccCccccccccccC|ckkkkccccccccccz|ckwekkcccccccccz|ckewgkkccccccccz|ckkGewGkkccccccz|cckkGewGkkcccccz|cczkkgewGkkccccz|cccckkGewgkkcccz|"
    "ccccckkgewGkkkkz|CccccckkGewgkekz|ccccccckkgekeGkz|cccccccckkkedkcz|cccccccckekGokkz|cccccccckkGkkOkz|ccccccccckkckkbz|Czzzzzzzzzzzzzzz",
    [1] = /* the windows of a menu */
    "CccccccccCcccccC|cgggggggggggggcz|cgGGGgkgGGGggkcz|cggCzgkggCzzdkcz|Cggdgdkggdgddkcz|cgdzzdkgdzddKkcz|cgdKdKkgdKdKKkcz|cgKKKKkgKKKKKkcz|"
    "cgKKKKkgKKKKKkcz|ckkkkkkkkkkkkkcz|cgggggggggggggcz|cggCzgzzzdKdKkcz|cggdgddddKdKKkcz|ckkkkkkkkkkkkkcz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
    [2] = /* a sword in a window */
    "CcccccCccccccccC|cgggggggggggggcz|cgGGGgGgGkkkkkcz|cggGgGggkkcCkkcz|cgGggggkkcCzkkcz|cgggggkkcCzkkkcz|cggggkkcCzkkdkcz|cgkkdkcCzkkdKkcz|"
    "cgkCkcCzkkdKKkcz|cgkzCkzkkKKKKkcz|cgdkkCCkKKKKKkcz|CgkCkkzCkKKKKkcz|cgkkkKkkkKKKKkcz|ckkkkkkkkkkkkkcz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
    [3] = /* a boot */
    "CccccccccccCcccC|cccckkkkkkcccccz|cccckGgddkcccccz|cccckGgdKkcccccz|cccckGggdkcccccz|cccckgGdKkcccCcz|CccckGgdgkcccccz|ccckGggddkkccccz|"
    "ccckGgGgdgdkkccz|ccckegGgggddKkcz|cCkkGgGgdgdKKkcz|cckggdgddKdKkkcz|cckkkkkdkkkkkkcz|cckdKkcckdKdkccz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
    [4] = /* a film */
    "CccCcccccccccccC|ckkkkkkkkkkkkkcz|ckckckckckckckcz|ckkkkkkkkkkkkkcz|ckeeeGGkeeeGGkcz|ckGeGGgkGeGGgkcz|ckGgGggkGgwggkcz|ckgggkdkgggkdkcz|"
    "CkgdkKkkgdkkkkcz|ckddddKkddddKkcz|ckdKdKKkdKdKKkcz|ckkkkkkkkkkkkkcz|ckCkCkCkCkCkCkcz|ckkkkkkkkkkkkkcz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
    [5] = /* a clock, and how fast */
    "CcccccccCccccccC|cccccCcccccccccz|cggggggggggggggz|cgggCcccCdddKdkz|cggCccgccCdczCkz|cgCccckccczdKKkz|cgcccckcccCcCKkz|cgcgcckkkgCKKKkz|"
    "cgccccccccCccCkz|cgCcccccccZKKKkz|cgKCccgccZKcCKkz|cgKKCCCzZKKKKKkz|CgKKKKKKKKKKKKkz|ckkkkkkkkkkkkkkz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
    [6] = /* a box for text */
    "CcccccccccccCccC|cccccccccCcccccz|cccccccccccccccz|Cccccccccccccccz|ckeGeGeGeGeGeGcz|cGwgggggggggwgkz|cGgkkkkkkkkkkgkz|cGgkddggggdddgkz|"
    "cGgkdggdgddKKgkz|cGgkggddKdKKKgkz|cGgKdKdKdKdKdgkz|cGegggggggggegkz|czkkkkkkkkkkkkkz|cccccccccccccCcz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
    [7] = /* a gamepad */
    "CccccCcccccccccC|ccccccggcccccccz|ccccCccgcccccccz|cccccccgzccccccz|ccckkkkkkkkkkccz|cckwcccccccCCkcz|ckwckCccccgcCCkz|ckckkkcggcgCgzkz|"
    "ckcckccccccgCzkz|ckcccCccccccCzkz|CkcCCCkkkkCzCzkz|ckCCCzkcckCCCzkz|cckCzkcccckCzkcz|ccckkcccccckkccz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
    [8] = /* a cog */
    "CcccccccccCccccC|ccccckccckcccccz|cccckGekGgkccccz|cccckeGGgGkcCccz|cckkkGGgGgkkkccz|CkGeGGkkkgdgdkcz|cceGGkccckgddccz|cckGgkccCkddkCcz|"
    "ccGgGkcCCkdKdccz|ckgGggkkkdKdKkcz|cckkkdgddKkkkccz|cccCkgddKdkccccz|ccCckddkdKkccccz|ccccckccckcccccz|cccccccccccccccz|Czzzzzzzzzzzzzzz",
};
static const char *const snes_group_art[] = {
    [0] = /* its number on a stone */
    "zccccCcccccccccZ|cccczccccccCCczZ|cccccccccccCcCzZ|ccccccccCcCcCCzZ|cccccCckkCCCCCzZ|ccccCckkbZzCCCzZ|zmmmmkkkkZCmmmzZ|ccmmCCZbkZmmCCzZ|"
    "cCmmCCmkkZmmCCzZ|cCmmCCmkkZmmCCzZ|cCmmCCmkkZCmmmzZ|cCCCCbkkkkkCzCzZ|cCCCCCZZZZZZCzzZ|cCCCCCzCCCzCzCzZ|czzzzzzzzzzzzzzZ|ZZZZZZZZZZZZZZZZ",
    [1] = /* its number on a stone */
    "zccccccccCcccccZ|ccccccccccccCCzZ|cccccccccccCcCzZ|czccccccCcCcCCzZ|cccccbkkkCCCCCzZ|cccckkZZbkCCCCzZ|cmmmmZZmkkZmmmzZ|ccmmCCmbkZZmzCzZ|"
    "cCmmCCkkZZmmCCzZ|cCmmCkbZZCmmCCzZ|zCmmkkZZmbCmmmzZ|cCCCkbkkkkZCCCzZ|cCCCCZZZZZZCCzzZ|cCCCCCCCCCzCzCzZ|czzzzzzzzzzzzzzZ|ZZZZZZZZZZZZZZZZ",
    [2] = /* its number on a stone */
    "zcccccccccccCccZ|ccccCccccczCCczZ|cccccccccCCCcCzZ|ccccccCcCcCcCCzZ|ccCckbkkkCCCCCzZ|zccckZZkbZCCCCzZ|cmmmmZkkZZCmmmzZ|ccmmCkkbkCmmCCzZ|"
    "cCmmCCZZkkmmCCzZ|cCmmCCmCkkZmCCzZ|cCmmkkmmkbZmmmzZ|cCCCCbkkkZZzCCzZ|cCCCCCZZZZCCCzzZ|cCCCCCCCCCzCzCzZ|czzzzzzzzzzzzzzZ|ZZZZZZZZZZZZZZZZ",
};

/* Its letters, 7 x 8, the first of each its character (others are the game's own, thickened: mm_draw.c), and after them
 * its small pictures. */
static const char *const snes_letters[] = {
    "!...##..|...##..|...##..|...##..|.......|...##..|...##..|.......",
    "\".##.##.|.##.##.|.#..#..|.......|.......|.......|.......|.......",
    "#..#.#..|.#####.|..#.#..|..#.#..|..#.#..|.#####.|..#.#..|.......",
    "%##...#.|##..#..|...#...|..#....|.#.....|#..##..|...##..|.......",
    "&.###...|##.##..|.###...|.###.##|##.###.|##..##.|.###.##|.......",
    "'...##..|...##..|..##...|.......|.......|.......|.......|.......",
    "(....##.|...##..|..##...|..##...|..##...|...##..|....##.|.......",
    ").##....|..##...|...##..|...##..|...##..|..##...|.##....|.......",
    "*.......|.#.#.#.|..###..|.#####.|..###..|.#.#.#.|.......|.......",
    "+.......|...#...|...#...|.#####.|...#...|...#...|.......|.......",
    ",.......|.......|.......|.......|..##...|..##...|.##....|.......",
    "-.......|.......|.......|.#####.|.......|.......|.......|.......",
    "........|.......|.......|.......|.......|.##....|.##....|.......",
    "/......#|.....#.|....#..|...#...|..#....|.#.....|#......|.......",
    "0.#####.|##...##|##...##|##...##|##...##|##...##|.#####.|.......",
    "1...##..|..###..|...##..|...##..|...##..|...##..|..####.|.......",
    "2.#####.|##...##|.....##|..####.|.##....|##.....|#######|.......",
    "3.#####.|##...##|.....##|..####.|.....##|##...##|.#####.|.......",
    "4...###.|..####.|.##.##.|##..##.|#######|....##.|....##.|.......",
    "5#######|##.....|######.|.....##|.....##|##...##|.#####.|.......",
    "6.#####.|##.....|######.|##...##|##...##|##...##|.#####.|.......",
    "7#######|##...##|....##.|...##..|..##...|..##...|..##...|.......",
    "8.#####.|##...##|##...##|.#####.|##...##|##...##|.#####.|.......",
    "9.#####.|##...##|##...##|.######|.....##|.....##|.#####.|.......",
    ":.......|...##..|...##..|.......|...##..|...##..|.......|.......",
    "?.#####.|##...##|.....##|...###.|.......|...##..|...##..|.......",
    "A..###..|.##.##.|##...##|##...##|#######|##...##|##...##|.......",
    "B######.|##...##|##...##|######.|##...##|##...##|######.|.......",
    "C.#####.|##...##|##.....|##.....|##.....|##...##|.#####.|.......",
    "D#####..|##..##.|##...##|##...##|##...##|##..##.|#####..|.......",
    "E#######|##.....|##.....|#####..|##.....|##.....|#######|.......",
    "F#######|##.....|##.....|#####..|##.....|##.....|##.....|.......",
    "G.#####.|##...##|##.....|##..###|##...##|##...##|.#####.|.......",
    "H##...##|##...##|##...##|#######|##...##|##...##|##...##|.......",
    "I.######|...##..|...##..|...##..|...##..|...##..|.######|.......",
    "J...####|.....##|.....##|.....##|##...##|##...##|.#####.|.......",
    "K##...##|##..##.|##.##..|####...|##.##..|##..##.|##...##|.......",
    "L##.....|##.....|##.....|##.....|##.....|##.....|#######|.......",
    "M##...##|###.###|#######|##.#.##|##.#.##|##...##|##...##|.......",
    "N##...##|###..##|####.##|##.####|##..###|##...##|##...##|.......",
    "O.#####.|##...##|##...##|##...##|##...##|##...##|.#####.|.......",
    "P######.|##...##|##...##|##...##|######.|##.....|##.....|.......",
    "Q.#####.|##...##|##...##|##...##|##.#.##|##..##.|.###.##|.......",
    "R######.|##...##|##...##|######.|##.##..|##..##.|##...##|.......",
    "S.#####.|##...##|##.....|.#####.|.....##|##...##|.#####.|.......",
    "T.######|...##..|...##..|...##..|...##..|...##..|...##..|.......",
    "U##...##|##...##|##...##|##...##|##...##|##...##|.#####.|.......",
    "V##...##|##...##|##...##|##...##|.##.##.|..###..|...#...|.......",
    "W##...##|##...##|##.#.##|##.#.##|#######|###.###|##...##|.......",
    "X##...##|.##.##.|..###..|...#...|..###..|.##.##.|##...##|.......",
    "Y.##..##|.##..##|.##..##|..####.|...##..|...##..|...##..|.......",
    "Z#######|....##.|...##..|..##...|.##....|##.....|#######|.......",
    "a.......|.......|.####..|....##.|.#####.|##..##.|.###.##|.......",
    "b##.....|##.....|######.|##...##|##...##|##...##|######.|.......",
    "c.......|.......|.#####.|##...##|##.....|##...##|.#####.|.......",
    "d.....##|.....##|.######|##...##|##...##|##...##|.######|.......",
    "e.......|.......|.#####.|##...##|#######|##.....|.#####.|.......",
    "f...###.|..##...|.#####.|..##...|..##...|..##...|..##...|.......",
    "g.......|.......|.######|##...##|##...##|.######|.....##|.#####.",
    "h##.....|##.....|######.|##...##|##...##|##...##|##...##|.......",
    "i...##..|.......|..###..|...##..|...##..|...##..|...##..|.......",
    "j....##.|.......|...###.|....##.|....##.|....##.|##..##.|.####..",
    "k##.....|##.....|##..##.|##.##..|####...|##.##..|##..##.|.......",
    "l..###..|...##..|...##..|...##..|...##..|...##..|...##..|.......",
    "m.......|.......|######.|##.#.##|##.#.##|##.#.##|##.#.##|.......",
    "n.......|.......|######.|##...##|##...##|##...##|##...##|.......",
    "o.......|.......|.#####.|##...##|##...##|##...##|.#####.|.......",
    "p.......|.......|######.|##...##|##...##|######.|##.....|##.....",
    "q.......|.......|.######|##...##|##...##|.######|.....##|.....##",
    "r.......|.......|##.###.|###..##|##.....|##.....|##.....|.......",
    "s.......|.......|.#####.|##.....|.#####.|.....##|######.|.......",
    "t..##...|..##...|.#####.|..##...|..##...|..##...|...###.|.......",
    "u.......|.......|##...##|##...##|##...##|##...##|.######|.......",
    "v.......|.......|##...##|##...##|.##.##.|..###..|...#...|.......",
    "w.......|.......|##.#.##|##.#.##|##.#.##|#######|.##.##.|.......",
    "x.......|.......|##...##|.##.##.|..###..|.##.##.|##...##|.......",
    "y.......|.......|##...##|##...##|##...##|.######|.....##|.#####.",
    "z.......|.......|######.|...##..|..##...|.##....|######.|.......",
};
static const char *const snes_small_art[] = { /* a star; the weapons by character; helm, armor, ring, shield */
    "...#...|...#...|#######|.#####.|..###..|.##.##.|.#...#.|.......", /* star */
    "#......|##.....|.##....|..##...|...##.#|....##.|...#.##|.......", /* sword */
    "###....|#..#...|#.#.#..|##...#.|.....##|....#.#|...####|.......", /* bow */
    ".......|##.....|######.|#######|...##..|..##...|..##...|.......", /* gun */
    ".##.##.|##...##|##...##|.##.##.|..###..|..###..|.#####.|.......", /* arm */
    "#......|##.....|###....|.###...|..###.#|...###.|..#####|.......", /* blade */
    ".......|.#####.|#.#.#.#|#######|#######|.#####.|..###..|.......", /* fist */
    ".####..|##..##.|#....#.|....##.|...##..|..##...|.##....|.......", /* scythe */
    ".......|..###..|.#####.|#######|##...##|##...##|.......|.......", /* helm */
    "##...##|#######|#######|.#####.|.#####.|.#####.|.##.##.|.......", /* armor */
    "...#...|..###..|...#...|.#####.|##...##|##...##|.#####.|.......", /* ring */
    "#######|#..#..#|#######|#..#..#|##.#.##|.#####.|..###..|.......", /* shield */
};

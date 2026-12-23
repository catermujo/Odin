package encoding_unicode_entity

/*
	------ GENERATED ------ DO NOT EDIT ------ GENERATED ------ DO NOT EDIT ------ GENERATED ------
*/

/*
	This file is generated from "https://github.com/w3c/xml-entities/blob/gh-pages/unicode.xml".

	UPDATE:
		- Ensure the XML file was downloaded using "tests/core/download_assets.sh" or ".bat".
		- Run "core/unicode/tools/generate_entity_table.odin"

	Odin unicode generated tables: https://github.com/odin-lang/Odin/tree/master/core/encoding/entity

		Copyright David Carlisle 1999-2025

		Use and distribution of this code are permitted under the terms of the
		W3C Software Notice and License.
		http://www.w3.org/Consortium/Legal/2002/copyright-software-20021231.html



		This file is a collection of information about how to map
		Unicode entities to LaTeX, and various SGML/XML entity
		sets (ISO and MathML/HTML). A Unicode character may be mapped
		to several entities.

		Originally designed by Sebastian Rahtz in conjunction with
		Barbara Beeton for the STIX project

	See also: LICENSE_table.md
*/

// `&lt;`
XML_NAME_TO_RUNE_MIN_LENGTH :: 2
// `&CounterClockwiseContourIntegral;`
XML_NAME_TO_RUNE_MAX_LENGTH :: 31

@(private="file")
XML_Entity_Entry :: struct {
	name:       string,
	decoded:    [2]rune,
	rune_count: int,
}

@(private="file", rodata)
xml_entity_entries := [?]XML_Entity_Entry{
	{"AElig", {'Æ', 0}, 1}, // LATIN CAPITAL LETTER AE
	{"AMP", {'&', 0}, 1}, // AMPERSAND
	{"Aacgr", {'\u0386', 0}, 1}, // GREEK CAPITAL LETTER ALPHA WITH TONOS
	{"Aacute", {'Á', 0}, 1}, // LATIN CAPITAL LETTER A WITH ACUTE
	{"Abreve", {'\u0102', 0}, 1}, // LATIN CAPITAL LETTER A WITH BREVE
	{"Acirc", {'Â', 0}, 1}, // LATIN CAPITAL LETTER A WITH CIRCUMFLEX
	{"Acy", {'\u0410', 0}, 1}, // CYRILLIC CAPITAL LETTER A
	{"Afr", {'\U0001d504', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL A
	{"Agr", {'\u0391', 0}, 1}, // GREEK CAPITAL LETTER ALPHA
	{"Agrave", {'À', 0}, 1}, // LATIN CAPITAL LETTER A WITH GRAVE
	{"Alpha", {'\u0391', 0}, 1}, // GREEK CAPITAL LETTER ALPHA
	{"Amacr", {'\u0100', 0}, 1}, // LATIN CAPITAL LETTER A WITH MACRON
	{"And", {'\u2a53', 0}, 1}, // DOUBLE LOGICAL AND
	{"Aogon", {'\u0104', 0}, 1}, // LATIN CAPITAL LETTER A WITH OGONEK
	{"Aopf", {'\U0001d538', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL A
	{"ApplyFunction", {'\u2061', 0}, 1}, // FUNCTION APPLICATION
	{"Aring", {'Å', 0}, 1}, // LATIN CAPITAL LETTER A WITH RING ABOVE
	{"Ascr", {'\U0001d49c', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL A
	{"Assign", {'\u2254', 0}, 1}, // COLON EQUALS
	{"Ast", {'\u2051', 0}, 1}, // TWO ASTERISKS ALIGNED VERTICALLY
	{"Atilde", {'Ã', 0}, 1}, // LATIN CAPITAL LETTER A WITH TILDE
	{"Auml", {'Ä', 0}, 1}, // LATIN CAPITAL LETTER A WITH DIAERESIS
	{"Backslash", {'\u2216', 0}, 1}, // SET MINUS
	{"Barint", {'\u2a0e', 0}, 1}, // INTEGRAL WITH DOUBLE STROKE
	{"Barv", {'\u2ae7', 0}, 1}, // SHORT DOWN TACK WITH OVERBAR
	{"Barwed", {'\u2306', 0}, 1}, // PERSPECTIVE
	{"Barwedl", {'\u2a5e', 0}, 1}, // LOGICAL AND WITH DOUBLE OVERBAR
	{"Bcy", {'\u0411', 0}, 1}, // CYRILLIC CAPITAL LETTER BE
	{"Because", {'\u2235', 0}, 1}, // BECAUSE
	{"Bernoullis", {'\u212c', 0}, 1}, // SCRIPT CAPITAL B
	{"Beta", {'\u0392', 0}, 1}, // GREEK CAPITAL LETTER BETA
	{"Bfr", {'\U0001d505', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL B
	{"Bgr", {'\u0392', 0}, 1}, // GREEK CAPITAL LETTER BETA
	{"Bopf", {'\U0001d539', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL B
	{"Breve", {'\u02d8', 0}, 1}, // BREVE
	{"Bscr", {'\u212c', 0}, 1}, // SCRIPT CAPITAL B
	{"Bumpeq", {'\u224e', 0}, 1}, // GEOMETRICALLY EQUIVALENT TO
	{"Bvert", {'\u2506', 0}, 1}, // BOX DRAWINGS LIGHT TRIPLE DASH VERTICAL
	{"CHcy", {'\u0427', 0}, 1}, // CYRILLIC CAPITAL LETTER CHE
	{"COPY", {'©', 0}, 1}, // COPYRIGHT SIGN
	{"Cacute", {'\u0106', 0}, 1}, // LATIN CAPITAL LETTER C WITH ACUTE
	{"Cap", {'\u22d2', 0}, 1}, // DOUBLE INTERSECTION
	{"CapitalDifferentialD", {'\u2145', 0}, 1}, // DOUBLE-STRUCK ITALIC CAPITAL D
	{"Cayleys", {'\u212d', 0}, 1}, // BLACK-LETTER CAPITAL C
	{"Ccaron", {'\u010c', 0}, 1}, // LATIN CAPITAL LETTER C WITH CARON
	{"Ccedil", {'Ç', 0}, 1}, // LATIN CAPITAL LETTER C WITH CEDILLA
	{"Ccirc", {'\u0108', 0}, 1}, // LATIN CAPITAL LETTER C WITH CIRCUMFLEX
	{"Cconint", {'\u2230', 0}, 1}, // VOLUME INTEGRAL
	{"Cdot", {'\u010a', 0}, 1}, // LATIN CAPITAL LETTER C WITH DOT ABOVE
	{"Cedilla", {'¸', 0}, 1}, // CEDILLA
	{"CenterDot", {'·', 0}, 1}, // MIDDLE DOT
	{"Cfr", {'\u212d', 0}, 1}, // BLACK-LETTER CAPITAL C
	{"Chi", {'\u03a7', 0}, 1}, // GREEK CAPITAL LETTER CHI
	{"CircleDot", {'\u2299', 0}, 1}, // CIRCLED DOT OPERATOR
	{"CircleMinus", {'\u2296', 0}, 1}, // CIRCLED MINUS
	{"CirclePlus", {'\u2295', 0}, 1}, // CIRCLED PLUS
	{"CircleTimes", {'\u2297', 0}, 1}, // CIRCLED TIMES
	{"ClockwiseContourIntegral", {'\u2232', 0}, 1}, // CLOCKWISE CONTOUR INTEGRAL
	{"CloseCurlyDoubleQuote", {'\u201d', 0}, 1}, // RIGHT DOUBLE QUOTATION MARK
	{"CloseCurlyQuote", {'\u2019', 0}, 1}, // RIGHT SINGLE QUOTATION MARK
	{"Colon", {'\u2237', 0}, 1}, // PROPORTION
	{"Colone", {'\u2a74', 0}, 1}, // DOUBLE COLON EQUAL
	{"Congruent", {'\u2261', 0}, 1}, // IDENTICAL TO
	{"Conint", {'\u222f', 0}, 1}, // SURFACE INTEGRAL
	{"ContourIntegral", {'\u222e', 0}, 1}, // CONTOUR INTEGRAL
	{"Copf", {'\u2102', 0}, 1}, // DOUBLE-STRUCK CAPITAL C
	{"Coproduct", {'\u2210', 0}, 1}, // N-ARY COPRODUCT
	{"CounterClockwiseContourIntegral", {'\u2233', 0}, 1}, // ANTICLOCKWISE CONTOUR INTEGRAL
	{"Cross", {'\u2a2f', 0}, 1}, // VECTOR OR CROSS PRODUCT
	{"Cscr", {'\U0001d49e', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL C
	{"Cup", {'\u22d3', 0}, 1}, // DOUBLE UNION
	{"CupCap", {'\u224d', 0}, 1}, // EQUIVALENT TO
	{"DD", {'\u2145', 0}, 1}, // DOUBLE-STRUCK ITALIC CAPITAL D
	{"DDotrahd", {'\u2911', 0}, 1}, // RIGHTWARDS ARROW WITH DOTTED STEM
	{"DJcy", {'\u0402', 0}, 1}, // CYRILLIC CAPITAL LETTER DJE
	{"DScy", {'\u0405', 0}, 1}, // CYRILLIC CAPITAL LETTER DZE
	{"DZcy", {'\u040f', 0}, 1}, // CYRILLIC CAPITAL LETTER DZHE
	{"Dagger", {'\u2021', 0}, 1}, // DOUBLE DAGGER
	{"Darr", {'\u21a1', 0}, 1}, // DOWNWARDS TWO HEADED ARROW
	{"Dashv", {'\u2ae4', 0}, 1}, // VERTICAL BAR DOUBLE LEFT TURNSTILE
	{"Dcaron", {'\u010e', 0}, 1}, // LATIN CAPITAL LETTER D WITH CARON
	{"Dcy", {'\u0414', 0}, 1}, // CYRILLIC CAPITAL LETTER DE
	{"Del", {'\u2207', 0}, 1}, // NABLA
	{"Delta", {'\u0394', 0}, 1}, // GREEK CAPITAL LETTER DELTA
	{"Dfr", {'\U0001d507', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL D
	{"Dgr", {'\u0394', 0}, 1}, // GREEK CAPITAL LETTER DELTA
	{"DiacriticalAcute", {'´', 0}, 1}, // ACUTE ACCENT
	{"DiacriticalDot", {'\u02d9', 0}, 1}, // DOT ABOVE
	{"DiacriticalDoubleAcute", {'\u02dd', 0}, 1}, // DOUBLE ACUTE ACCENT
	{"DiacriticalGrave", {'`', 0}, 1}, // GRAVE ACCENT
	{"DiacriticalTilde", {'\u02dc', 0}, 1}, // SMALL TILDE
	{"Diamond", {'\u22c4', 0}, 1}, // DIAMOND OPERATOR
	{"DifferentialD", {'\u2146', 0}, 1}, // DOUBLE-STRUCK ITALIC SMALL D
	{"Dopf", {'\U0001d53b', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL D
	{"Dot", {'¨', 0}, 1}, // DIAERESIS
	{"DotDot", {'\u20dc', 0}, 1}, // COMBINING FOUR DOTS ABOVE
	{"DotEqual", {'\u2250', 0}, 1}, // APPROACHES THE LIMIT
	{"DoubleContourIntegral", {'\u222f', 0}, 1}, // SURFACE INTEGRAL
	{"DoubleDot", {'¨', 0}, 1}, // DIAERESIS
	{"DoubleDownArrow", {'\u21d3', 0}, 1}, // DOWNWARDS DOUBLE ARROW
	{"DoubleLeftArrow", {'\u21d0', 0}, 1}, // LEFTWARDS DOUBLE ARROW
	{"DoubleLeftRightArrow", {'\u21d4', 0}, 1}, // LEFT RIGHT DOUBLE ARROW
	{"DoubleLeftTee", {'\u2ae4', 0}, 1}, // VERTICAL BAR DOUBLE LEFT TURNSTILE
	{"DoubleLongLeftArrow", {'\u27f8', 0}, 1}, // LONG LEFTWARDS DOUBLE ARROW
	{"DoubleLongLeftRightArrow", {'\u27fa', 0}, 1}, // LONG LEFT RIGHT DOUBLE ARROW
	{"DoubleLongRightArrow", {'\u27f9', 0}, 1}, // LONG RIGHTWARDS DOUBLE ARROW
	{"DoubleRightArrow", {'\u21d2', 0}, 1}, // RIGHTWARDS DOUBLE ARROW
	{"DoubleRightTee", {'\u22a8', 0}, 1}, // TRUE
	{"DoubleUpArrow", {'\u21d1', 0}, 1}, // UPWARDS DOUBLE ARROW
	{"DoubleUpDownArrow", {'\u21d5', 0}, 1}, // UP DOWN DOUBLE ARROW
	{"DoubleVerticalBar", {'\u2225', 0}, 1}, // PARALLEL TO
	{"DownArrow", {'\u2193', 0}, 1}, // DOWNWARDS ARROW
	{"DownArrowBar", {'\u2913', 0}, 1}, // DOWNWARDS ARROW TO BAR
	{"DownArrowUpArrow", {'\u21f5', 0}, 1}, // DOWNWARDS ARROW LEFTWARDS OF UPWARDS ARROW
	{"DownBreve", {'\u0311', 0}, 1}, // COMBINING INVERTED BREVE
	{"DownLeftRightVector", {'\u2950', 0}, 1}, // LEFT BARB DOWN RIGHT BARB DOWN HARPOON
	{"DownLeftTeeVector", {'\u295e', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWN FROM BAR
	{"DownLeftVector", {'\u21bd', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWNWARDS
	{"DownLeftVectorBar", {'\u2956', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWN TO BAR
	{"DownRightTeeVector", {'\u295f', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWN FROM BAR
	{"DownRightVector", {'\u21c1', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWNWARDS
	{"DownRightVectorBar", {'\u2957', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWN TO BAR
	{"DownTee", {'\u22a4', 0}, 1}, // DOWN TACK
	{"DownTeeArrow", {'\u21a7', 0}, 1}, // DOWNWARDS ARROW FROM BAR
	{"Downarrow", {'\u21d3', 0}, 1}, // DOWNWARDS DOUBLE ARROW
	{"Dscr", {'\U0001d49f', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL D
	{"Dstrok", {'\u0110', 0}, 1}, // LATIN CAPITAL LETTER D WITH STROKE
	{"EEacgr", {'\u0389', 0}, 1}, // GREEK CAPITAL LETTER ETA WITH TONOS
	{"EEgr", {'\u0397', 0}, 1}, // GREEK CAPITAL LETTER ETA
	{"ENG", {'\u014a', 0}, 1}, // LATIN CAPITAL LETTER ENG
	{"ETH", {'Ð', 0}, 1}, // LATIN CAPITAL LETTER ETH
	{"Eacgr", {'\u0388', 0}, 1}, // GREEK CAPITAL LETTER EPSILON WITH TONOS
	{"Eacute", {'É', 0}, 1}, // LATIN CAPITAL LETTER E WITH ACUTE
	{"Ecaron", {'\u011a', 0}, 1}, // LATIN CAPITAL LETTER E WITH CARON
	{"Ecirc", {'Ê', 0}, 1}, // LATIN CAPITAL LETTER E WITH CIRCUMFLEX
	{"Ecy", {'\u042d', 0}, 1}, // CYRILLIC CAPITAL LETTER E
	{"Edot", {'\u0116', 0}, 1}, // LATIN CAPITAL LETTER E WITH DOT ABOVE
	{"Efr", {'\U0001d508', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL E
	{"Egr", {'\u0395', 0}, 1}, // GREEK CAPITAL LETTER EPSILON
	{"Egrave", {'È', 0}, 1}, // LATIN CAPITAL LETTER E WITH GRAVE
	{"Element", {'\u2208', 0}, 1}, // ELEMENT OF
	{"Emacr", {'\u0112', 0}, 1}, // LATIN CAPITAL LETTER E WITH MACRON
	{"EmptySmallSquare", {'\u25fb', 0}, 1}, // WHITE MEDIUM SQUARE
	{"EmptyVerySmallSquare", {'\u25ab', 0}, 1}, // WHITE SMALL SQUARE
	{"Eogon", {'\u0118', 0}, 1}, // LATIN CAPITAL LETTER E WITH OGONEK
	{"Eopf", {'\U0001d53c', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL E
	{"Epsilon", {'\u0395', 0}, 1}, // GREEK CAPITAL LETTER EPSILON
	{"Equal", {'\u2a75', 0}, 1}, // TWO CONSECUTIVE EQUALS SIGNS
	{"EqualTilde", {'\u2242', 0}, 1}, // MINUS TILDE
	{"Equilibrium", {'\u21cc', 0}, 1}, // RIGHTWARDS HARPOON OVER LEFTWARDS HARPOON
	{"Escr", {'\u2130', 0}, 1}, // SCRIPT CAPITAL E
	{"Esim", {'\u2a73', 0}, 1}, // EQUALS SIGN ABOVE TILDE OPERATOR
	{"Eta", {'\u0397', 0}, 1}, // GREEK CAPITAL LETTER ETA
	{"Euml", {'Ë', 0}, 1}, // LATIN CAPITAL LETTER E WITH DIAERESIS
	{"Exists", {'\u2203', 0}, 1}, // THERE EXISTS
	{"ExponentialE", {'\u2147', 0}, 1}, // DOUBLE-STRUCK ITALIC SMALL E
	{"Fcy", {'\u0424', 0}, 1}, // CYRILLIC CAPITAL LETTER EF
	{"Ffr", {'\U0001d509', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL F
	{"FilledSmallSquare", {'\u25fc', 0}, 1}, // BLACK MEDIUM SQUARE
	{"FilledVerySmallSquare", {'\u25aa', 0}, 1}, // BLACK SMALL SQUARE
	{"Fopf", {'\U0001d53d', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL F
	{"ForAll", {'\u2200', 0}, 1}, // FOR ALL
	{"Fouriertrf", {'\u2131', 0}, 1}, // SCRIPT CAPITAL F
	{"Fscr", {'\u2131', 0}, 1}, // SCRIPT CAPITAL F
	{"GJcy", {'\u0403', 0}, 1}, // CYRILLIC CAPITAL LETTER GJE
	{"GT", {'>', 0}, 1}, // GREATER-THAN SIGN
	{"Game", {'\u2141', 0}, 1}, // TURNED SANS-SERIF CAPITAL G
	{"Gamma", {'\u0393', 0}, 1}, // GREEK CAPITAL LETTER GAMMA
	{"Gammad", {'\u03dc', 0}, 1}, // GREEK LETTER DIGAMMA
	{"Gbreve", {'\u011e', 0}, 1}, // LATIN CAPITAL LETTER G WITH BREVE
	{"Gcedil", {'\u0122', 0}, 1}, // LATIN CAPITAL LETTER G WITH CEDILLA
	{"Gcirc", {'\u011c', 0}, 1}, // LATIN CAPITAL LETTER G WITH CIRCUMFLEX
	{"Gcy", {'\u0413', 0}, 1}, // CYRILLIC CAPITAL LETTER GHE
	{"Gdot", {'\u0120', 0}, 1}, // LATIN CAPITAL LETTER G WITH DOT ABOVE
	{"Gfr", {'\U0001d50a', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL G
	{"Gg", {'\u22d9', 0}, 1}, // VERY MUCH GREATER-THAN
	{"Ggr", {'\u0393', 0}, 1}, // GREEK CAPITAL LETTER GAMMA
	{"Gopf", {'\U0001d53e', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL G
	{"GreaterEqual", {'\u2265', 0}, 1}, // GREATER-THAN OR EQUAL TO
	{"GreaterEqualLess", {'\u22db', 0}, 1}, // GREATER-THAN EQUAL TO OR LESS-THAN
	{"GreaterFullEqual", {'\u2267', 0}, 1}, // GREATER-THAN OVER EQUAL TO
	{"GreaterGreater", {'\u2aa2', 0}, 1}, // DOUBLE NESTED GREATER-THAN
	{"GreaterLess", {'\u2277', 0}, 1}, // GREATER-THAN OR LESS-THAN
	{"GreaterSlantEqual", {'\u2a7e', 0}, 1}, // GREATER-THAN OR SLANTED EQUAL TO
	{"GreaterTilde", {'\u2273', 0}, 1}, // GREATER-THAN OR EQUIVALENT TO
	{"Gscr", {'\U0001d4a2', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL G
	{"Gt", {'\u226b', 0}, 1}, // MUCH GREATER-THAN
	{"HARDcy", {'\u042a', 0}, 1}, // CYRILLIC CAPITAL LETTER HARD SIGN
	{"Hacek", {'\u02c7', 0}, 1}, // CARON
	{"Hat", {'^', 0}, 1}, // CIRCUMFLEX ACCENT
	{"Hcirc", {'\u0124', 0}, 1}, // LATIN CAPITAL LETTER H WITH CIRCUMFLEX
	{"Hfr", {'\u210c', 0}, 1}, // BLACK-LETTER CAPITAL H
	{"HilbertSpace", {'\u210b', 0}, 1}, // SCRIPT CAPITAL H
	{"Hopf", {'\u210d', 0}, 1}, // DOUBLE-STRUCK CAPITAL H
	{"HorizontalLine", {'\u2500', 0}, 1}, // BOX DRAWINGS LIGHT HORIZONTAL
	{"Hscr", {'\u210b', 0}, 1}, // SCRIPT CAPITAL H
	{"Hstrok", {'\u0126', 0}, 1}, // LATIN CAPITAL LETTER H WITH STROKE
	{"HumpDownHump", {'\u224e', 0}, 1}, // GEOMETRICALLY EQUIVALENT TO
	{"HumpEqual", {'\u224f', 0}, 1}, // DIFFERENCE BETWEEN
	{"IEcy", {'\u0415', 0}, 1}, // CYRILLIC CAPITAL LETTER IE
	{"IJlig", {'\u0132', 0}, 1}, // LATIN CAPITAL LIGATURE IJ
	{"IOcy", {'\u0401', 0}, 1}, // CYRILLIC CAPITAL LETTER IO
	{"Iacgr", {'\u038a', 0}, 1}, // GREEK CAPITAL LETTER IOTA WITH TONOS
	{"Iacute", {'Í', 0}, 1}, // LATIN CAPITAL LETTER I WITH ACUTE
	{"Icirc", {'Î', 0}, 1}, // LATIN CAPITAL LETTER I WITH CIRCUMFLEX
	{"Icy", {'\u0418', 0}, 1}, // CYRILLIC CAPITAL LETTER I
	{"Idigr", {'\u03aa', 0}, 1}, // GREEK CAPITAL LETTER IOTA WITH DIALYTIKA
	{"Idot", {'\u0130', 0}, 1}, // LATIN CAPITAL LETTER I WITH DOT ABOVE
	{"Ifr", {'\u2111', 0}, 1}, // BLACK-LETTER CAPITAL I
	{"Igr", {'\u0399', 0}, 1}, // GREEK CAPITAL LETTER IOTA
	{"Igrave", {'Ì', 0}, 1}, // LATIN CAPITAL LETTER I WITH GRAVE
	{"Im", {'\u2111', 0}, 1}, // BLACK-LETTER CAPITAL I
	{"Imacr", {'\u012a', 0}, 1}, // LATIN CAPITAL LETTER I WITH MACRON
	{"ImaginaryI", {'\u2148', 0}, 1}, // DOUBLE-STRUCK ITALIC SMALL I
	{"Implies", {'\u21d2', 0}, 1}, // RIGHTWARDS DOUBLE ARROW
	{"Int", {'\u222c', 0}, 1}, // DOUBLE INTEGRAL
	{"Integral", {'\u222b', 0}, 1}, // INTEGRAL
	{"Intersection", {'\u22c2', 0}, 1}, // N-ARY INTERSECTION
	{"InvisibleComma", {'\u2063', 0}, 1}, // INVISIBLE SEPARATOR
	{"InvisibleTimes", {'\u2062', 0}, 1}, // INVISIBLE TIMES
	{"Iogon", {'\u012e', 0}, 1}, // LATIN CAPITAL LETTER I WITH OGONEK
	{"Iopf", {'\U0001d540', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL I
	{"Iota", {'\u0399', 0}, 1}, // GREEK CAPITAL LETTER IOTA
	{"Iscr", {'\u2110', 0}, 1}, // SCRIPT CAPITAL I
	{"Itilde", {'\u0128', 0}, 1}, // LATIN CAPITAL LETTER I WITH TILDE
	{"Iukcy", {'\u0406', 0}, 1}, // CYRILLIC CAPITAL LETTER BYELORUSSIAN-UKRAINIAN I
	{"Iuml", {'Ï', 0}, 1}, // LATIN CAPITAL LETTER I WITH DIAERESIS
	{"Jcirc", {'\u0134', 0}, 1}, // LATIN CAPITAL LETTER J WITH CIRCUMFLEX
	{"Jcy", {'\u0419', 0}, 1}, // CYRILLIC CAPITAL LETTER SHORT I
	{"Jfr", {'\U0001d50d', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL J
	{"Jopf", {'\U0001d541', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL J
	{"Jscr", {'\U0001d4a5', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL J
	{"Jsercy", {'\u0408', 0}, 1}, // CYRILLIC CAPITAL LETTER JE
	{"Jukcy", {'\u0404', 0}, 1}, // CYRILLIC CAPITAL LETTER UKRAINIAN IE
	{"KHcy", {'\u0425', 0}, 1}, // CYRILLIC CAPITAL LETTER HA
	{"KHgr", {'\u03a7', 0}, 1}, // GREEK CAPITAL LETTER CHI
	{"KJcy", {'\u040c', 0}, 1}, // CYRILLIC CAPITAL LETTER KJE
	{"Kappa", {'\u039a', 0}, 1}, // GREEK CAPITAL LETTER KAPPA
	{"Kcedil", {'\u0136', 0}, 1}, // LATIN CAPITAL LETTER K WITH CEDILLA
	{"Kcy", {'\u041a', 0}, 1}, // CYRILLIC CAPITAL LETTER KA
	{"Kfr", {'\U0001d50e', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL K
	{"Kgr", {'\u039a', 0}, 1}, // GREEK CAPITAL LETTER KAPPA
	{"Kopf", {'\U0001d542', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL K
	{"Kscr", {'\U0001d4a6', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL K
	{"LJcy", {'\u0409', 0}, 1}, // CYRILLIC CAPITAL LETTER LJE
	{"LT", {'<', 0}, 1}, // LESS-THAN SIGN
	{"Lacute", {'\u0139', 0}, 1}, // LATIN CAPITAL LETTER L WITH ACUTE
	{"Lambda", {'\u039b', 0}, 1}, // GREEK CAPITAL LETTER LAMDA
	{"Lang", {'\u27ea', 0}, 1}, // MATHEMATICAL LEFT DOUBLE ANGLE BRACKET
	{"Laplacetrf", {'\u2112', 0}, 1}, // SCRIPT CAPITAL L
	{"Larr", {'\u219e', 0}, 1}, // LEFTWARDS TWO HEADED ARROW
	{"Lcaron", {'\u013d', 0}, 1}, // LATIN CAPITAL LETTER L WITH CARON
	{"Lcedil", {'\u013b', 0}, 1}, // LATIN CAPITAL LETTER L WITH CEDILLA
	{"Lcy", {'\u041b', 0}, 1}, // CYRILLIC CAPITAL LETTER EL
	{"LeftAngleBracket", {'\u27e8', 0}, 1}, // MATHEMATICAL LEFT ANGLE BRACKET
	{"LeftArrow", {'\u2190', 0}, 1}, // LEFTWARDS ARROW
	{"LeftArrowBar", {'\u21e4', 0}, 1}, // LEFTWARDS ARROW TO BAR
	{"LeftArrowRightArrow", {'\u21c6', 0}, 1}, // LEFTWARDS ARROW OVER RIGHTWARDS ARROW
	{"LeftCeiling", {'\u2308', 0}, 1}, // LEFT CEILING
	{"LeftDoubleBracket", {'\u27e6', 0}, 1}, // MATHEMATICAL LEFT WHITE SQUARE BRACKET
	{"LeftDownTeeVector", {'\u2961', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFT FROM BAR
	{"LeftDownVector", {'\u21c3', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFTWARDS
	{"LeftDownVectorBar", {'\u2959', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFT TO BAR
	{"LeftFloor", {'\u230a', 0}, 1}, // LEFT FLOOR
	{"LeftRightArrow", {'\u2194', 0}, 1}, // LEFT RIGHT ARROW
	{"LeftRightVector", {'\u294e', 0}, 1}, // LEFT BARB UP RIGHT BARB UP HARPOON
	{"LeftTee", {'\u22a3', 0}, 1}, // LEFT TACK
	{"LeftTeeArrow", {'\u21a4', 0}, 1}, // LEFTWARDS ARROW FROM BAR
	{"LeftTeeVector", {'\u295a', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UP FROM BAR
	{"LeftTriangle", {'\u22b2', 0}, 1}, // NORMAL SUBGROUP OF
	{"LeftTriangleBar", {'\u29cf', 0}, 1}, // LEFT TRIANGLE BESIDE VERTICAL BAR
	{"LeftTriangleEqual", {'\u22b4', 0}, 1}, // NORMAL SUBGROUP OF OR EQUAL TO
	{"LeftUpDownVector", {'\u2951', 0}, 1}, // UP BARB LEFT DOWN BARB LEFT HARPOON
	{"LeftUpTeeVector", {'\u2960', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFT FROM BAR
	{"LeftUpVector", {'\u21bf', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFTWARDS
	{"LeftUpVectorBar", {'\u2958', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFT TO BAR
	{"LeftVector", {'\u21bc', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UPWARDS
	{"LeftVectorBar", {'\u2952', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UP TO BAR
	{"Leftarrow", {'\u21d0', 0}, 1}, // LEFTWARDS DOUBLE ARROW
	{"Leftrightarrow", {'\u21d4', 0}, 1}, // LEFT RIGHT DOUBLE ARROW
	{"LessEqualGreater", {'\u22da', 0}, 1}, // LESS-THAN EQUAL TO OR GREATER-THAN
	{"LessFullEqual", {'\u2266', 0}, 1}, // LESS-THAN OVER EQUAL TO
	{"LessGreater", {'\u2276', 0}, 1}, // LESS-THAN OR GREATER-THAN
	{"LessLess", {'\u2aa1', 0}, 1}, // DOUBLE NESTED LESS-THAN
	{"LessSlantEqual", {'\u2a7d', 0}, 1}, // LESS-THAN OR SLANTED EQUAL TO
	{"LessTilde", {'\u2272', 0}, 1}, // LESS-THAN OR EQUIVALENT TO
	{"Lfr", {'\U0001d50f', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL L
	{"Lgr", {'\u039b', 0}, 1}, // GREEK CAPITAL LETTER LAMDA
	{"Ll", {'\u22d8', 0}, 1}, // VERY MUCH LESS-THAN
	{"Lleftarrow", {'\u21da', 0}, 1}, // LEFTWARDS TRIPLE ARROW
	{"Lmidot", {'\u013f', 0}, 1}, // LATIN CAPITAL LETTER L WITH MIDDLE DOT
	{"LongLeftArrow", {'\u27f5', 0}, 1}, // LONG LEFTWARDS ARROW
	{"LongLeftRightArrow", {'\u27f7', 0}, 1}, // LONG LEFT RIGHT ARROW
	{"LongRightArrow", {'\u27f6', 0}, 1}, // LONG RIGHTWARDS ARROW
	{"Longleftarrow", {'\u27f8', 0}, 1}, // LONG LEFTWARDS DOUBLE ARROW
	{"Longleftrightarrow", {'\u27fa', 0}, 1}, // LONG LEFT RIGHT DOUBLE ARROW
	{"Longrightarrow", {'\u27f9', 0}, 1}, // LONG RIGHTWARDS DOUBLE ARROW
	{"Lopf", {'\U0001d543', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL L
	{"LowerLeftArrow", {'\u2199', 0}, 1}, // SOUTH WEST ARROW
	{"LowerRightArrow", {'\u2198', 0}, 1}, // SOUTH EAST ARROW
	{"Lscr", {'\u2112', 0}, 1}, // SCRIPT CAPITAL L
	{"Lsh", {'\u21b0', 0}, 1}, // UPWARDS ARROW WITH TIP LEFTWARDS
	{"Lstrok", {'\u0141', 0}, 1}, // LATIN CAPITAL LETTER L WITH STROKE
	{"Lt", {'\u226a', 0}, 1}, // MUCH LESS-THAN
	{"Ltbar", {'\u2aa3', 0}, 1}, // DOUBLE NESTED LESS-THAN WITH UNDERBAR
	{"Map", {'\u2905', 0}, 1}, // RIGHTWARDS TWO-HEADED ARROW FROM BAR
	{"Mapfrom", {'\u2906', 0}, 1}, // LEFTWARDS DOUBLE ARROW FROM BAR
	{"Mapto", {'\u2907', 0}, 1}, // RIGHTWARDS DOUBLE ARROW FROM BAR
	{"Mcy", {'\u041c', 0}, 1}, // CYRILLIC CAPITAL LETTER EM
	{"MediumSpace", {'\u205f', 0}, 1}, // MEDIUM MATHEMATICAL SPACE
	{"Mellintrf", {'\u2133', 0}, 1}, // SCRIPT CAPITAL M
	{"Mfr", {'\U0001d510', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL M
	{"Mgr", {'\u039c', 0}, 1}, // GREEK CAPITAL LETTER MU
	{"MinusPlus", {'\u2213', 0}, 1}, // MINUS-OR-PLUS SIGN
	{"Mopf", {'\U0001d544', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL M
	{"Mscr", {'\u2133', 0}, 1}, // SCRIPT CAPITAL M
	{"Mu", {'\u039c', 0}, 1}, // GREEK CAPITAL LETTER MU
	{"NJcy", {'\u040a', 0}, 1}, // CYRILLIC CAPITAL LETTER NJE
	{"Nacute", {'\u0143', 0}, 1}, // LATIN CAPITAL LETTER N WITH ACUTE
	{"Ncaron", {'\u0147', 0}, 1}, // LATIN CAPITAL LETTER N WITH CARON
	{"Ncedil", {'\u0145', 0}, 1}, // LATIN CAPITAL LETTER N WITH CEDILLA
	{"Ncy", {'\u041d', 0}, 1}, // CYRILLIC CAPITAL LETTER EN
	{"NegativeMediumSpace", {'\u200b', 0}, 1}, // ZERO WIDTH SPACE
	{"NegativeThickSpace", {'\u200b', 0}, 1}, // ZERO WIDTH SPACE
	{"NegativeThinSpace", {'\u200b', 0}, 1}, // ZERO WIDTH SPACE
	{"NegativeVeryThinSpace", {'\u200b', 0}, 1}, // ZERO WIDTH SPACE
	{"NestedGreaterGreater", {'\u226b', 0}, 1}, // MUCH GREATER-THAN
	{"NestedLessLess", {'\u226a', 0}, 1}, // MUCH LESS-THAN
	{"NewLine", {'\n', 0}, 1}, // LINE FEED (LF)
	{"Nfr", {'\U0001d511', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL N
	{"Ngr", {'\u039d', 0}, 1}, // GREEK CAPITAL LETTER NU
	{"NoBreak", {'\u2060', 0}, 1}, // WORD JOINER
	{"NonBreakingSpace", {'\u00a0', 0}, 1}, // NO-BREAK SPACE
	{"Nopf", {'\u2115', 0}, 1}, // DOUBLE-STRUCK CAPITAL N
	{"Not", {'\u2aec', 0}, 1}, // DOUBLE STROKE NOT SIGN
	{"NotCongruent", {'\u2262', 0}, 1}, // NOT IDENTICAL TO
	{"NotCupCap", {'\u226d', 0}, 1}, // NOT EQUIVALENT TO
	{"NotDoubleVerticalBar", {'\u2226', 0}, 1}, // NOT PARALLEL TO
	{"NotElement", {'\u2209', 0}, 1}, // NOT AN ELEMENT OF
	{"NotEqual", {'\u2260', 0}, 1}, // NOT EQUAL TO
	{"NotEqualTilde", {'\u2242', '\u0338'}, 2}, // MINUS TILDE with slash
	{"NotExists", {'\u2204', 0}, 1}, // THERE DOES NOT EXIST
	{"NotGreater", {'\u226f', 0}, 1}, // NOT GREATER-THAN
	{"NotGreaterEqual", {'\u2271', 0}, 1}, // NEITHER GREATER-THAN NOR EQUAL TO
	{"NotGreaterFullEqual", {'\u2267', '\u0338'}, 2}, // GREATER-THAN OVER EQUAL TO with slash
	{"NotGreaterGreater", {'\u226b', '\u0338'}, 2}, // MUCH GREATER THAN with slash
	{"NotGreaterLess", {'\u2279', 0}, 1}, // NEITHER GREATER-THAN NOR LESS-THAN
	{"NotGreaterSlantEqual", {'\u2a7e', '\u0338'}, 2}, // GREATER-THAN OR SLANTED EQUAL TO with slash
	{"NotGreaterTilde", {'\u2275', 0}, 1}, // NEITHER GREATER-THAN NOR EQUIVALENT TO
	{"NotHumpDownHump", {'\u224e', '\u0338'}, 2}, // GEOMETRICALLY EQUIVALENT TO with slash
	{"NotHumpEqual", {'\u224f', '\u0338'}, 2}, // DIFFERENCE BETWEEN with slash
	{"NotLeftTriangle", {'\u22ea', 0}, 1}, // NOT NORMAL SUBGROUP OF
	{"NotLeftTriangleBar", {'\u29cf', '\u0338'}, 2}, // LEFT TRIANGLE BESIDE VERTICAL BAR with slash
	{"NotLeftTriangleEqual", {'\u22ec', 0}, 1}, // NOT NORMAL SUBGROUP OF OR EQUAL TO
	{"NotLess", {'\u226e', 0}, 1}, // NOT LESS-THAN
	{"NotLessEqual", {'\u2270', 0}, 1}, // NEITHER LESS-THAN NOR EQUAL TO
	{"NotLessGreater", {'\u2278', 0}, 1}, // NEITHER LESS-THAN NOR GREATER-THAN
	{"NotLessLess", {'\u226a', '\u0338'}, 2}, // MUCH LESS THAN with slash
	{"NotLessSlantEqual", {'\u2a7d', '\u0338'}, 2}, // LESS-THAN OR SLANTED EQUAL TO with slash
	{"NotLessTilde", {'\u2274', 0}, 1}, // NEITHER LESS-THAN NOR EQUIVALENT TO
	{"NotNestedGreaterGreater", {'\u2aa2', '\u0338'}, 2}, // DOUBLE NESTED GREATER-THAN with slash
	{"NotNestedLessLess", {'\u2aa1', '\u0338'}, 2}, // DOUBLE NESTED LESS-THAN with slash
	{"NotPrecedes", {'\u2280', 0}, 1}, // DOES NOT PRECEDE
	{"NotPrecedesEqual", {'\u2aaf', '\u0338'}, 2}, // PRECEDES ABOVE SINGLE-LINE EQUALS SIGN with slash
	{"NotPrecedesSlantEqual", {'\u22e0', 0}, 1}, // DOES NOT PRECEDE OR EQUAL
	{"NotReverseElement", {'\u220c', 0}, 1}, // DOES NOT CONTAIN AS MEMBER
	{"NotRightTriangle", {'\u22eb', 0}, 1}, // DOES NOT CONTAIN AS NORMAL SUBGROUP
	{"NotRightTriangleBar", {'\u29d0', '\u0338'}, 2}, // VERTICAL BAR BESIDE RIGHT TRIANGLE with slash
	{"NotRightTriangleEqual", {'\u22ed', 0}, 1}, // DOES NOT CONTAIN AS NORMAL SUBGROUP OR EQUAL
	{"NotSquareSubset", {'\u228f', '\u0338'}, 2}, // SQUARE IMAGE OF with slash
	{"NotSquareSubsetEqual", {'\u22e2', 0}, 1}, // NOT SQUARE IMAGE OF OR EQUAL TO
	{"NotSquareSuperset", {'\u2290', '\u0338'}, 2}, // SQUARE ORIGINAL OF with slash
	{"NotSquareSupersetEqual", {'\u22e3', 0}, 1}, // NOT SQUARE ORIGINAL OF OR EQUAL TO
	{"NotSubset", {'\u2282', '\u20d2'}, 2}, // SUBSET OF with vertical line
	{"NotSubsetEqual", {'\u2288', 0}, 1}, // NEITHER A SUBSET OF NOR EQUAL TO
	{"NotSucceeds", {'\u2281', 0}, 1}, // DOES NOT SUCCEED
	{"NotSucceedsEqual", {'\u2ab0', '\u0338'}, 2}, // SUCCEEDS ABOVE SINGLE-LINE EQUALS SIGN with slash
	{"NotSucceedsSlantEqual", {'\u22e1', 0}, 1}, // DOES NOT SUCCEED OR EQUAL
	{"NotSucceedsTilde", {'\u227f', '\u0338'}, 2}, // SUCCEEDS OR EQUIVALENT TO with slash
	{"NotSuperset", {'\u2283', '\u20d2'}, 2}, // SUPERSET OF with vertical line
	{"NotSupersetEqual", {'\u2289', 0}, 1}, // NEITHER A SUPERSET OF NOR EQUAL TO
	{"NotTilde", {'\u2241', 0}, 1}, // NOT TILDE
	{"NotTildeEqual", {'\u2244', 0}, 1}, // NOT ASYMPTOTICALLY EQUAL TO
	{"NotTildeFullEqual", {'\u2247', 0}, 1}, // NEITHER APPROXIMATELY NOR ACTUALLY EQUAL TO
	{"NotTildeTilde", {'\u2249', 0}, 1}, // NOT ALMOST EQUAL TO
	{"NotVerticalBar", {'\u2224', 0}, 1}, // DOES NOT DIVIDE
	{"Nscr", {'\U0001d4a9', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL N
	{"Ntilde", {'Ñ', 0}, 1}, // LATIN CAPITAL LETTER N WITH TILDE
	{"Nu", {'\u039d', 0}, 1}, // GREEK CAPITAL LETTER NU
	{"OElig", {'\u0152', 0}, 1}, // LATIN CAPITAL LIGATURE OE
	{"OHacgr", {'\u038f', 0}, 1}, // GREEK CAPITAL LETTER OMEGA WITH TONOS
	{"OHgr", {'\u03a9', 0}, 1}, // GREEK CAPITAL LETTER OMEGA
	{"Oacgr", {'\u038c', 0}, 1}, // GREEK CAPITAL LETTER OMICRON WITH TONOS
	{"Oacute", {'Ó', 0}, 1}, // LATIN CAPITAL LETTER O WITH ACUTE
	{"Ocirc", {'Ô', 0}, 1}, // LATIN CAPITAL LETTER O WITH CIRCUMFLEX
	{"Ocy", {'\u041e', 0}, 1}, // CYRILLIC CAPITAL LETTER O
	{"Odblac", {'\u0150', 0}, 1}, // LATIN CAPITAL LETTER O WITH DOUBLE ACUTE
	{"Ofr", {'\U0001d512', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL O
	{"Ogr", {'\u039f', 0}, 1}, // GREEK CAPITAL LETTER OMICRON
	{"Ograve", {'Ò', 0}, 1}, // LATIN CAPITAL LETTER O WITH GRAVE
	{"Omacr", {'\u014c', 0}, 1}, // LATIN CAPITAL LETTER O WITH MACRON
	{"Omega", {'\u03a9', 0}, 1}, // GREEK CAPITAL LETTER OMEGA
	{"Omicron", {'\u039f', 0}, 1}, // GREEK CAPITAL LETTER OMICRON
	{"Oopf", {'\U0001d546', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL O
	{"OpenCurlyDoubleQuote", {'\u201c', 0}, 1}, // LEFT DOUBLE QUOTATION MARK
	{"OpenCurlyQuote", {'\u2018', 0}, 1}, // LEFT SINGLE QUOTATION MARK
	{"Or", {'\u2a54', 0}, 1}, // DOUBLE LOGICAL OR
	{"Oscr", {'\U0001d4aa', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL O
	{"Oslash", {'Ø', 0}, 1}, // LATIN CAPITAL LETTER O WITH STROKE
	{"Otilde", {'Õ', 0}, 1}, // LATIN CAPITAL LETTER O WITH TILDE
	{"Otimes", {'\u2a37', 0}, 1}, // MULTIPLICATION SIGN IN DOUBLE CIRCLE
	{"Ouml", {'Ö', 0}, 1}, // LATIN CAPITAL LETTER O WITH DIAERESIS
	{"OverBar", {'\u203e', 0}, 1}, // OVERLINE
	{"OverBrace", {'\u23de', 0}, 1}, // TOP CURLY BRACKET
	{"OverBracket", {'\u23b4', 0}, 1}, // TOP SQUARE BRACKET
	{"OverParenthesis", {'\u23dc', 0}, 1}, // TOP PARENTHESIS
	{"PHgr", {'\u03a6', 0}, 1}, // GREEK CAPITAL LETTER PHI
	{"PSgr", {'\u03a8', 0}, 1}, // GREEK CAPITAL LETTER PSI
	{"PartialD", {'\u2202', 0}, 1}, // PARTIAL DIFFERENTIAL
	{"Pcy", {'\u041f', 0}, 1}, // CYRILLIC CAPITAL LETTER PE
	{"Pfr", {'\U0001d513', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL P
	{"Pgr", {'\u03a0', 0}, 1}, // GREEK CAPITAL LETTER PI
	{"Phi", {'\u03a6', 0}, 1}, // GREEK CAPITAL LETTER PHI
	{"Pi", {'\u03a0', 0}, 1}, // GREEK CAPITAL LETTER PI
	{"PlusMinus", {'±', 0}, 1}, // PLUS-MINUS SIGN
	{"Poincareplane", {'\u210c', 0}, 1}, // BLACK-LETTER CAPITAL H
	{"Popf", {'\u2119', 0}, 1}, // DOUBLE-STRUCK CAPITAL P
	{"Pr", {'\u2abb', 0}, 1}, // DOUBLE PRECEDES
	{"Precedes", {'\u227a', 0}, 1}, // PRECEDES
	{"PrecedesEqual", {'\u2aaf', 0}, 1}, // PRECEDES ABOVE SINGLE-LINE EQUALS SIGN
	{"PrecedesSlantEqual", {'\u227c', 0}, 1}, // PRECEDES OR EQUAL TO
	{"PrecedesTilde", {'\u227e', 0}, 1}, // PRECEDES OR EQUIVALENT TO
	{"Prime", {'\u2033', 0}, 1}, // DOUBLE PRIME
	{"Product", {'\u220f', 0}, 1}, // N-ARY PRODUCT
	{"Proportion", {'\u2237', 0}, 1}, // PROPORTION
	{"Proportional", {'\u221d', 0}, 1}, // PROPORTIONAL TO
	{"Pscr", {'\U0001d4ab', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL P
	{"Psi", {'\u03a8', 0}, 1}, // GREEK CAPITAL LETTER PSI
	{"QUOT", {'"', 0}, 1}, // QUOTATION MARK
	{"Qfr", {'\U0001d514', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL Q
	{"Qopf", {'\u211a', 0}, 1}, // DOUBLE-STRUCK CAPITAL Q
	{"Qscr", {'\U0001d4ac', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL Q
	{"RBarr", {'\u2910', 0}, 1}, // RIGHTWARDS TWO-HEADED TRIPLE DASH ARROW
	{"REG", {'®', 0}, 1}, // REGISTERED SIGN
	{"Racute", {'\u0154', 0}, 1}, // LATIN CAPITAL LETTER R WITH ACUTE
	{"Rang", {'\u27eb', 0}, 1}, // MATHEMATICAL RIGHT DOUBLE ANGLE BRACKET
	{"Rarr", {'\u21a0', 0}, 1}, // RIGHTWARDS TWO HEADED ARROW
	{"Rarrtl", {'\u2916', 0}, 1}, // RIGHTWARDS TWO-HEADED ARROW WITH TAIL
	{"Rcaron", {'\u0158', 0}, 1}, // LATIN CAPITAL LETTER R WITH CARON
	{"Rcedil", {'\u0156', 0}, 1}, // LATIN CAPITAL LETTER R WITH CEDILLA
	{"Rcy", {'\u0420', 0}, 1}, // CYRILLIC CAPITAL LETTER ER
	{"Re", {'\u211c', 0}, 1}, // BLACK-LETTER CAPITAL R
	{"ReverseElement", {'\u220b', 0}, 1}, // CONTAINS AS MEMBER
	{"ReverseEquilibrium", {'\u21cb', 0}, 1}, // LEFTWARDS HARPOON OVER RIGHTWARDS HARPOON
	{"ReverseUpEquilibrium", {'\u296f', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFT BESIDE UPWARDS HARPOON WITH BARB RIGHT
	{"Rfr", {'\u211c', 0}, 1}, // BLACK-LETTER CAPITAL R
	{"Rgr", {'\u03a1', 0}, 1}, // GREEK CAPITAL LETTER RHO
	{"Rho", {'\u03a1', 0}, 1}, // GREEK CAPITAL LETTER RHO
	{"RightAngleBracket", {'\u27e9', 0}, 1}, // MATHEMATICAL RIGHT ANGLE BRACKET
	{"RightArrow", {'\u2192', 0}, 1}, // RIGHTWARDS ARROW
	{"RightArrowBar", {'\u21e5', 0}, 1}, // RIGHTWARDS ARROW TO BAR
	{"RightArrowLeftArrow", {'\u21c4', 0}, 1}, // RIGHTWARDS ARROW OVER LEFTWARDS ARROW
	{"RightCeiling", {'\u2309', 0}, 1}, // RIGHT CEILING
	{"RightDoubleBracket", {'\u27e7', 0}, 1}, // MATHEMATICAL RIGHT WHITE SQUARE BRACKET
	{"RightDownTeeVector", {'\u295d', 0}, 1}, // DOWNWARDS HARPOON WITH BARB RIGHT FROM BAR
	{"RightDownVector", {'\u21c2', 0}, 1}, // DOWNWARDS HARPOON WITH BARB RIGHTWARDS
	{"RightDownVectorBar", {'\u2955', 0}, 1}, // DOWNWARDS HARPOON WITH BARB RIGHT TO BAR
	{"RightFloor", {'\u230b', 0}, 1}, // RIGHT FLOOR
	{"RightTee", {'\u22a2', 0}, 1}, // RIGHT TACK
	{"RightTeeArrow", {'\u21a6', 0}, 1}, // RIGHTWARDS ARROW FROM BAR
	{"RightTeeVector", {'\u295b', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UP FROM BAR
	{"RightTriangle", {'\u22b3', 0}, 1}, // CONTAINS AS NORMAL SUBGROUP
	{"RightTriangleBar", {'\u29d0', 0}, 1}, // VERTICAL BAR BESIDE RIGHT TRIANGLE
	{"RightTriangleEqual", {'\u22b5', 0}, 1}, // CONTAINS AS NORMAL SUBGROUP OR EQUAL TO
	{"RightUpDownVector", {'\u294f', 0}, 1}, // UP BARB RIGHT DOWN BARB RIGHT HARPOON
	{"RightUpTeeVector", {'\u295c', 0}, 1}, // UPWARDS HARPOON WITH BARB RIGHT FROM BAR
	{"RightUpVector", {'\u21be', 0}, 1}, // UPWARDS HARPOON WITH BARB RIGHTWARDS
	{"RightUpVectorBar", {'\u2954', 0}, 1}, // UPWARDS HARPOON WITH BARB RIGHT TO BAR
	{"RightVector", {'\u21c0', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UPWARDS
	{"RightVectorBar", {'\u2953', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UP TO BAR
	{"Rightarrow", {'\u21d2', 0}, 1}, // RIGHTWARDS DOUBLE ARROW
	{"Ropf", {'\u211d', 0}, 1}, // DOUBLE-STRUCK CAPITAL R
	{"RoundImplies", {'\u2970', 0}, 1}, // RIGHT DOUBLE ARROW WITH ROUNDED HEAD
	{"Rrightarrow", {'\u21db', 0}, 1}, // RIGHTWARDS TRIPLE ARROW
	{"Rscr", {'\u211b', 0}, 1}, // SCRIPT CAPITAL R
	{"Rsh", {'\u21b1', 0}, 1}, // UPWARDS ARROW WITH TIP RIGHTWARDS
	{"RuleDelayed", {'\u29f4', 0}, 1}, // RULE-DELAYED
	{"SHCHcy", {'\u0429', 0}, 1}, // CYRILLIC CAPITAL LETTER SHCHA
	{"SHcy", {'\u0428', 0}, 1}, // CYRILLIC CAPITAL LETTER SHA
	{"SOFTcy", {'\u042c', 0}, 1}, // CYRILLIC CAPITAL LETTER SOFT SIGN
	{"Sacute", {'\u015a', 0}, 1}, // LATIN CAPITAL LETTER S WITH ACUTE
	{"Sc", {'\u2abc', 0}, 1}, // DOUBLE SUCCEEDS
	{"Scaron", {'\u0160', 0}, 1}, // LATIN CAPITAL LETTER S WITH CARON
	{"Scedil", {'\u015e', 0}, 1}, // LATIN CAPITAL LETTER S WITH CEDILLA
	{"Scirc", {'\u015c', 0}, 1}, // LATIN CAPITAL LETTER S WITH CIRCUMFLEX
	{"Scy", {'\u0421', 0}, 1}, // CYRILLIC CAPITAL LETTER ES
	{"Sfr", {'\U0001d516', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL S
	{"Sgr", {'\u03a3', 0}, 1}, // GREEK CAPITAL LETTER SIGMA
	{"ShortDownArrow", {'\u2193', 0}, 1}, // DOWNWARDS ARROW
	{"ShortLeftArrow", {'\u2190', 0}, 1}, // LEFTWARDS ARROW
	{"ShortRightArrow", {'\u2192', 0}, 1}, // RIGHTWARDS ARROW
	{"ShortUpArrow", {'\u2191', 0}, 1}, // UPWARDS ARROW
	{"Sigma", {'\u03a3', 0}, 1}, // GREEK CAPITAL LETTER SIGMA
	{"SmallCircle", {'\u2218', 0}, 1}, // RING OPERATOR
	{"Sopf", {'\U0001d54a', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL S
	{"Sqrt", {'\u221a', 0}, 1}, // SQUARE ROOT
	{"Square", {'\u25a1', 0}, 1}, // WHITE SQUARE
	{"SquareIntersection", {'\u2293', 0}, 1}, // SQUARE CAP
	{"SquareSubset", {'\u228f', 0}, 1}, // SQUARE IMAGE OF
	{"SquareSubsetEqual", {'\u2291', 0}, 1}, // SQUARE IMAGE OF OR EQUAL TO
	{"SquareSuperset", {'\u2290', 0}, 1}, // SQUARE ORIGINAL OF
	{"SquareSupersetEqual", {'\u2292', 0}, 1}, // SQUARE ORIGINAL OF OR EQUAL TO
	{"SquareUnion", {'\u2294', 0}, 1}, // SQUARE CUP
	{"Sscr", {'\U0001d4ae', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL S
	{"Star", {'\u22c6', 0}, 1}, // STAR OPERATOR
	{"Sub", {'\u22d0', 0}, 1}, // DOUBLE SUBSET
	{"Subset", {'\u22d0', 0}, 1}, // DOUBLE SUBSET
	{"SubsetEqual", {'\u2286', 0}, 1}, // SUBSET OF OR EQUAL TO
	{"Succeeds", {'\u227b', 0}, 1}, // SUCCEEDS
	{"SucceedsEqual", {'\u2ab0', 0}, 1}, // SUCCEEDS ABOVE SINGLE-LINE EQUALS SIGN
	{"SucceedsSlantEqual", {'\u227d', 0}, 1}, // SUCCEEDS OR EQUAL TO
	{"SucceedsTilde", {'\u227f', 0}, 1}, // SUCCEEDS OR EQUIVALENT TO
	{"SuchThat", {'\u220b', 0}, 1}, // CONTAINS AS MEMBER
	{"Sum", {'\u2211', 0}, 1}, // N-ARY SUMMATION
	{"Sup", {'\u22d1', 0}, 1}, // DOUBLE SUPERSET
	{"Superset", {'\u2283', 0}, 1}, // SUPERSET OF
	{"SupersetEqual", {'\u2287', 0}, 1}, // SUPERSET OF OR EQUAL TO
	{"Supset", {'\u22d1', 0}, 1}, // DOUBLE SUPERSET
	{"THORN", {'Þ', 0}, 1}, // LATIN CAPITAL LETTER THORN
	{"THgr", {'\u0398', 0}, 1}, // GREEK CAPITAL LETTER THETA
	{"TRADE", {'\u2122', 0}, 1}, // TRADE MARK SIGN
	{"TSHcy", {'\u040b', 0}, 1}, // CYRILLIC CAPITAL LETTER TSHE
	{"TScy", {'\u0426', 0}, 1}, // CYRILLIC CAPITAL LETTER TSE
	{"Tab", {'\t', 0}, 1}, // CHARACTER TABULATION
	{"Tau", {'\u03a4', 0}, 1}, // GREEK CAPITAL LETTER TAU
	{"Tcaron", {'\u0164', 0}, 1}, // LATIN CAPITAL LETTER T WITH CARON
	{"Tcedil", {'\u0162', 0}, 1}, // LATIN CAPITAL LETTER T WITH CEDILLA
	{"Tcy", {'\u0422', 0}, 1}, // CYRILLIC CAPITAL LETTER TE
	{"Tfr", {'\U0001d517', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL T
	{"Tgr", {'\u03a4', 0}, 1}, // GREEK CAPITAL LETTER TAU
	{"Therefore", {'\u2234', 0}, 1}, // THEREFORE
	{"Theta", {'\u0398', 0}, 1}, // GREEK CAPITAL LETTER THETA
	{"Thetav", {'\u03f4', 0}, 1}, // GREEK CAPITAL THETA SYMBOL
	{"ThickSpace", {'\u205f', '\u200a'}, 2}, // space of width 5/18 em
	{"ThinSpace", {'\u2009', 0}, 1}, // THIN SPACE
	{"Tilde", {'\u223c', 0}, 1}, // TILDE OPERATOR
	{"TildeEqual", {'\u2243', 0}, 1}, // ASYMPTOTICALLY EQUAL TO
	{"TildeFullEqual", {'\u2245', 0}, 1}, // APPROXIMATELY EQUAL TO
	{"TildeTilde", {'\u2248', 0}, 1}, // ALMOST EQUAL TO
	{"Topf", {'\U0001d54b', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL T
	{"TripleDot", {'\u20db', 0}, 1}, // COMBINING THREE DOTS ABOVE
	{"Tscr", {'\U0001d4af', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL T
	{"Tstrok", {'\u0166', 0}, 1}, // LATIN CAPITAL LETTER T WITH STROKE
	{"Uacgr", {'\u038e', 0}, 1}, // GREEK CAPITAL LETTER UPSILON WITH TONOS
	{"Uacute", {'Ú', 0}, 1}, // LATIN CAPITAL LETTER U WITH ACUTE
	{"Uarr", {'\u219f', 0}, 1}, // UPWARDS TWO HEADED ARROW
	{"Uarrocir", {'\u2949', 0}, 1}, // UPWARDS TWO-HEADED ARROW FROM SMALL CIRCLE
	{"Ubrcy", {'\u040e', 0}, 1}, // CYRILLIC CAPITAL LETTER SHORT U
	{"Ubreve", {'\u016c', 0}, 1}, // LATIN CAPITAL LETTER U WITH BREVE
	{"Ucirc", {'Û', 0}, 1}, // LATIN CAPITAL LETTER U WITH CIRCUMFLEX
	{"Ucy", {'\u0423', 0}, 1}, // CYRILLIC CAPITAL LETTER U
	{"Udblac", {'\u0170', 0}, 1}, // LATIN CAPITAL LETTER U WITH DOUBLE ACUTE
	{"Udigr", {'\u03ab', 0}, 1}, // GREEK CAPITAL LETTER UPSILON WITH DIALYTIKA
	{"Ufr", {'\U0001d518', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL U
	{"Ugr", {'\u03a5', 0}, 1}, // GREEK CAPITAL LETTER UPSILON
	{"Ugrave", {'Ù', 0}, 1}, // LATIN CAPITAL LETTER U WITH GRAVE
	{"Umacr", {'\u016a', 0}, 1}, // LATIN CAPITAL LETTER U WITH MACRON
	{"UnderBar", {'_', 0}, 1}, // LOW LINE
	{"UnderBrace", {'\u23df', 0}, 1}, // BOTTOM CURLY BRACKET
	{"UnderBracket", {'\u23b5', 0}, 1}, // BOTTOM SQUARE BRACKET
	{"UnderParenthesis", {'\u23dd', 0}, 1}, // BOTTOM PARENTHESIS
	{"Union", {'\u22c3', 0}, 1}, // N-ARY UNION
	{"UnionPlus", {'\u228e', 0}, 1}, // MULTISET UNION
	{"Uogon", {'\u0172', 0}, 1}, // LATIN CAPITAL LETTER U WITH OGONEK
	{"Uopf", {'\U0001d54c', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL U
	{"UpArrow", {'\u2191', 0}, 1}, // UPWARDS ARROW
	{"UpArrowBar", {'\u2912', 0}, 1}, // UPWARDS ARROW TO BAR
	{"UpArrowDownArrow", {'\u21c5', 0}, 1}, // UPWARDS ARROW LEFTWARDS OF DOWNWARDS ARROW
	{"UpDownArrow", {'\u2195', 0}, 1}, // UP DOWN ARROW
	{"UpEquilibrium", {'\u296e', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFT BESIDE DOWNWARDS HARPOON WITH BARB RIGHT
	{"UpTee", {'\u22a5', 0}, 1}, // UP TACK
	{"UpTeeArrow", {'\u21a5', 0}, 1}, // UPWARDS ARROW FROM BAR
	{"Uparrow", {'\u21d1', 0}, 1}, // UPWARDS DOUBLE ARROW
	{"Updownarrow", {'\u21d5', 0}, 1}, // UP DOWN DOUBLE ARROW
	{"UpperLeftArrow", {'\u2196', 0}, 1}, // NORTH WEST ARROW
	{"UpperRightArrow", {'\u2197', 0}, 1}, // NORTH EAST ARROW
	{"Upsi", {'\u03d2', 0}, 1}, // GREEK UPSILON WITH HOOK SYMBOL
	{"Upsilon", {'\u03a5', 0}, 1}, // GREEK CAPITAL LETTER UPSILON
	{"Uring", {'\u016e', 0}, 1}, // LATIN CAPITAL LETTER U WITH RING ABOVE
	{"Uscr", {'\U0001d4b0', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL U
	{"Utilde", {'\u0168', 0}, 1}, // LATIN CAPITAL LETTER U WITH TILDE
	{"Uuml", {'Ü', 0}, 1}, // LATIN CAPITAL LETTER U WITH DIAERESIS
	{"VDash", {'\u22ab', 0}, 1}, // DOUBLE VERTICAL BAR DOUBLE RIGHT TURNSTILE
	{"Vbar", {'\u2aeb', 0}, 1}, // DOUBLE UP TACK
	{"Vcy", {'\u0412', 0}, 1}, // CYRILLIC CAPITAL LETTER VE
	{"Vdash", {'\u22a9', 0}, 1}, // FORCES
	{"Vdashl", {'\u2ae6', 0}, 1}, // LONG DASH FROM LEFT MEMBER OF DOUBLE VERTICAL
	{"Vee", {'\u22c1', 0}, 1}, // N-ARY LOGICAL OR
	{"Verbar", {'\u2016', 0}, 1}, // DOUBLE VERTICAL LINE
	{"Vert", {'\u2016', 0}, 1}, // DOUBLE VERTICAL LINE
	{"VerticalBar", {'\u2223', 0}, 1}, // DIVIDES
	{"VerticalLine", {'|', 0}, 1}, // VERTICAL LINE
	{"VerticalSeparator", {'\u2758', 0}, 1}, // LIGHT VERTICAL BAR
	{"VerticalTilde", {'\u2240', 0}, 1}, // WREATH PRODUCT
	{"VeryThinSpace", {'\u200a', 0}, 1}, // HAIR SPACE
	{"Vfr", {'\U0001d519', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL V
	{"Vopf", {'\U0001d54d', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL V
	{"Vscr", {'\U0001d4b1', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL V
	{"Vvdash", {'\u22aa', 0}, 1}, // TRIPLE VERTICAL BAR RIGHT TURNSTILE
	{"Wcirc", {'\u0174', 0}, 1}, // LATIN CAPITAL LETTER W WITH CIRCUMFLEX
	{"Wedge", {'\u22c0', 0}, 1}, // N-ARY LOGICAL AND
	{"Wfr", {'\U0001d51a', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL W
	{"Wopf", {'\U0001d54e', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL W
	{"Wscr", {'\U0001d4b2', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL W
	{"Xfr", {'\U0001d51b', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL X
	{"Xgr", {'\u039e', 0}, 1}, // GREEK CAPITAL LETTER XI
	{"Xi", {'\u039e', 0}, 1}, // GREEK CAPITAL LETTER XI
	{"Xopf", {'\U0001d54f', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL X
	{"Xscr", {'\U0001d4b3', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL X
	{"YAcy", {'\u042f', 0}, 1}, // CYRILLIC CAPITAL LETTER YA
	{"YIcy", {'\u0407', 0}, 1}, // CYRILLIC CAPITAL LETTER YI
	{"YUcy", {'\u042e', 0}, 1}, // CYRILLIC CAPITAL LETTER YU
	{"Yacute", {'Ý', 0}, 1}, // LATIN CAPITAL LETTER Y WITH ACUTE
	{"Ycirc", {'\u0176', 0}, 1}, // LATIN CAPITAL LETTER Y WITH CIRCUMFLEX
	{"Ycy", {'\u042b', 0}, 1}, // CYRILLIC CAPITAL LETTER YERU
	{"Yfr", {'\U0001d51c', 0}, 1}, // MATHEMATICAL FRAKTUR CAPITAL Y
	{"Yopf", {'\U0001d550', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK CAPITAL Y
	{"Yscr", {'\U0001d4b4', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL Y
	{"Yuml", {'\u0178', 0}, 1}, // LATIN CAPITAL LETTER Y WITH DIAERESIS
	{"ZHcy", {'\u0416', 0}, 1}, // CYRILLIC CAPITAL LETTER ZHE
	{"Zacute", {'\u0179', 0}, 1}, // LATIN CAPITAL LETTER Z WITH ACUTE
	{"Zcaron", {'\u017d', 0}, 1}, // LATIN CAPITAL LETTER Z WITH CARON
	{"Zcy", {'\u0417', 0}, 1}, // CYRILLIC CAPITAL LETTER ZE
	{"Zdot", {'\u017b', 0}, 1}, // LATIN CAPITAL LETTER Z WITH DOT ABOVE
	{"ZeroWidthSpace", {'\u200b', 0}, 1}, // ZERO WIDTH SPACE
	{"Zeta", {'\u0396', 0}, 1}, // GREEK CAPITAL LETTER ZETA
	{"Zfr", {'\u2128', 0}, 1}, // BLACK-LETTER CAPITAL Z
	{"Zgr", {'\u0396', 0}, 1}, // GREEK CAPITAL LETTER ZETA
	{"Zopf", {'\u2124', 0}, 1}, // DOUBLE-STRUCK CAPITAL Z
	{"Zscr", {'\U0001d4b5', 0}, 1}, // MATHEMATICAL SCRIPT CAPITAL Z
	{"aacgr", {'\u03ac', 0}, 1}, // GREEK SMALL LETTER ALPHA WITH TONOS
	{"aacute", {'á', 0}, 1}, // LATIN SMALL LETTER A WITH ACUTE
	{"abreve", {'\u0103', 0}, 1}, // LATIN SMALL LETTER A WITH BREVE
	{"ac", {'\u223e', 0}, 1}, // INVERTED LAZY S
	{"acE", {'\u223e', '\u0333'}, 2}, // INVERTED LAZY S with double underline
	{"acd", {'\u223f', 0}, 1}, // SINE WAVE
	{"acirc", {'â', 0}, 1}, // LATIN SMALL LETTER A WITH CIRCUMFLEX
	{"actuary", {'\u20e7', 0}, 1}, // COMBINING ANNUITY SYMBOL
	{"acute", {'´', 0}, 1}, // ACUTE ACCENT
	{"acy", {'\u0430', 0}, 1}, // CYRILLIC SMALL LETTER A
	{"aelig", {'æ', 0}, 1}, // LATIN SMALL LETTER AE
	{"af", {'\u2061', 0}, 1}, // FUNCTION APPLICATION
	{"afr", {'\U0001d51e', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL A
	{"agr", {'\u03b1', 0}, 1}, // GREEK SMALL LETTER ALPHA
	{"agrave", {'à', 0}, 1}, // LATIN SMALL LETTER A WITH GRAVE
	{"alefsym", {'\u2135', 0}, 1}, // ALEF SYMBOL
	{"aleph", {'\u2135', 0}, 1}, // ALEF SYMBOL
	{"alpha", {'\u03b1', 0}, 1}, // GREEK SMALL LETTER ALPHA
	{"amacr", {'\u0101', 0}, 1}, // LATIN SMALL LETTER A WITH MACRON
	{"amalg", {'\u2a3f', 0}, 1}, // AMALGAMATION OR COPRODUCT
	{"amp", {'&', 0}, 1}, // AMPERSAND
	{"and", {'\u2227', 0}, 1}, // LOGICAL AND
	{"andand", {'\u2a55', 0}, 1}, // TWO INTERSECTING LOGICAL AND
	{"andd", {'\u2a5c', 0}, 1}, // LOGICAL AND WITH HORIZONTAL DASH
	{"andslope", {'\u2a58', 0}, 1}, // SLOPING LARGE AND
	{"andv", {'\u2a5a', 0}, 1}, // LOGICAL AND WITH MIDDLE STEM
	{"ang", {'\u2220', 0}, 1}, // ANGLE
	{"ang90", {'\u221f', 0}, 1}, // RIGHT ANGLE
	{"angdnl", {'\u29a2', 0}, 1}, // TURNED ANGLE
	{"angdnr", {'\u299f', 0}, 1}, // ACUTE ANGLE
	{"ange", {'\u29a4', 0}, 1}, // ANGLE WITH UNDERBAR
	{"angle", {'\u2220', 0}, 1}, // ANGLE
	{"angles", {'\u299e', 0}, 1}, // ANGLE WITH S INSIDE
	{"angmsd", {'\u2221', 0}, 1}, // MEASURED ANGLE
	{"angmsdaa", {'\u29a8', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING UP AND RIGHT
	{"angmsdab", {'\u29a9', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING UP AND LEFT
	{"angmsdac", {'\u29aa', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING DOWN AND RIGHT
	{"angmsdad", {'\u29ab', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING DOWN AND LEFT
	{"angmsdae", {'\u29ac', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING RIGHT AND UP
	{"angmsdaf", {'\u29ad', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING LEFT AND UP
	{"angmsdag", {'\u29ae', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING RIGHT AND DOWN
	{"angmsdah", {'\u29af', 0}, 1}, // MEASURED ANGLE WITH OPEN ARM ENDING IN ARROW POINTING LEFT AND DOWN
	{"angrt", {'\u221f', 0}, 1}, // RIGHT ANGLE
	{"angrtvb", {'\u22be', 0}, 1}, // RIGHT ANGLE WITH ARC
	{"angrtvbd", {'\u299d', 0}, 1}, // MEASURED RIGHT ANGLE WITH DOT
	{"angsph", {'\u2222', 0}, 1}, // SPHERICAL ANGLE
	{"angst", {'Å', 0}, 1}, // LATIN CAPITAL LETTER A WITH RING ABOVE
	{"angupl", {'\u29a3', 0}, 1}, // REVERSED ANGLE
	{"angzarr", {'\u237c', 0}, 1}, // RIGHT ANGLE WITH DOWNWARDS ZIGZAG ARROW
	{"aogon", {'\u0105', 0}, 1}, // LATIN SMALL LETTER A WITH OGONEK
	{"aopf", {'\U0001d552', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL A
	{"ap", {'\u2248', 0}, 1}, // ALMOST EQUAL TO
	{"apE", {'\u2a70', 0}, 1}, // APPROXIMATELY EQUAL OR EQUAL TO
	{"apacir", {'\u2a6f', 0}, 1}, // ALMOST EQUAL TO WITH CIRCUMFLEX ACCENT
	{"ape", {'\u224a', 0}, 1}, // ALMOST EQUAL OR EQUAL TO
	{"apid", {'\u224b', 0}, 1}, // TRIPLE TILDE
	{"apos", {'\'', 0}, 1}, // APOSTROPHE
	{"approx", {'\u2248', 0}, 1}, // ALMOST EQUAL TO
	{"approxeq", {'\u224a', 0}, 1}, // ALMOST EQUAL OR EQUAL TO
	{"aring", {'å', 0}, 1}, // LATIN SMALL LETTER A WITH RING ABOVE
	{"arrllsr", {'\u2943', 0}, 1}, // LEFTWARDS ARROW ABOVE SHORT RIGHTWARDS ARROW
	{"arrlrsl", {'\u2942', 0}, 1}, // RIGHTWARDS ARROW ABOVE SHORT LEFTWARDS ARROW
	{"arrsrll", {'\u2944', 0}, 1}, // SHORT RIGHTWARDS ARROW ABOVE LEFTWARDS ARROW
	{"ascr", {'\U0001d4b6', 0}, 1}, // MATHEMATICAL SCRIPT SMALL A
	{"ast", {'*', 0}, 1}, // ASTERISK
	{"astb", {'\u29c6', 0}, 1}, // SQUARED ASTERISK
	{"asymp", {'\u2248', 0}, 1}, // ALMOST EQUAL TO
	{"asympeq", {'\u224d', 0}, 1}, // EQUIVALENT TO
	{"atilde", {'ã', 0}, 1}, // LATIN SMALL LETTER A WITH TILDE
	{"auml", {'ä', 0}, 1}, // LATIN SMALL LETTER A WITH DIAERESIS
	{"awconint", {'\u2233', 0}, 1}, // ANTICLOCKWISE CONTOUR INTEGRAL
	{"awint", {'\u2a11', 0}, 1}, // ANTICLOCKWISE INTEGRATION
	{"b.Delta", {'\U0001d6ab', 0}, 1}, // MATHEMATICAL BOLD CAPITAL DELTA
	{"b.Gamma", {'\U0001d6aa', 0}, 1}, // MATHEMATICAL BOLD CAPITAL GAMMA
	{"b.Gammad", {'\U0001d7ca', 0}, 1}, // MATHEMATICAL BOLD CAPITAL DIGAMMA
	{"b.Lambda", {'\U0001d6b2', 0}, 1}, // MATHEMATICAL BOLD CAPITAL LAMDA
	{"b.Omega", {'\U0001d6c0', 0}, 1}, // MATHEMATICAL BOLD CAPITAL OMEGA
	{"b.Phi", {'\U0001d6bd', 0}, 1}, // MATHEMATICAL BOLD CAPITAL PHI
	{"b.Pi", {'\U0001d6b7', 0}, 1}, // MATHEMATICAL BOLD CAPITAL PI
	{"b.Psi", {'\U0001d6bf', 0}, 1}, // MATHEMATICAL BOLD CAPITAL PSI
	{"b.Sigma", {'\U0001d6ba', 0}, 1}, // MATHEMATICAL BOLD CAPITAL SIGMA
	{"b.Theta", {'\U0001d6af', 0}, 1}, // MATHEMATICAL BOLD CAPITAL THETA
	{"b.Upsi", {'\U0001d6bc', 0}, 1}, // MATHEMATICAL BOLD CAPITAL UPSILON
	{"b.Xi", {'\U0001d6b5', 0}, 1}, // MATHEMATICAL BOLD CAPITAL XI
	{"b.alpha", {'\U0001d6c2', 0}, 1}, // MATHEMATICAL BOLD SMALL ALPHA
	{"b.beta", {'\U0001d6c3', 0}, 1}, // MATHEMATICAL BOLD SMALL BETA
	{"b.chi", {'\U0001d6d8', 0}, 1}, // MATHEMATICAL BOLD SMALL CHI
	{"b.delta", {'\U0001d6c5', 0}, 1}, // MATHEMATICAL BOLD SMALL DELTA
	{"b.epsi", {'\U0001d6c6', 0}, 1}, // MATHEMATICAL BOLD SMALL EPSILON
	{"b.epsiv", {'\U0001d6dc', 0}, 1}, // MATHEMATICAL BOLD EPSILON SYMBOL
	{"b.eta", {'\U0001d6c8', 0}, 1}, // MATHEMATICAL BOLD SMALL ETA
	{"b.gamma", {'\U0001d6c4', 0}, 1}, // MATHEMATICAL BOLD SMALL GAMMA
	{"b.gammad", {'\U0001d7cb', 0}, 1}, // MATHEMATICAL BOLD SMALL DIGAMMA
	{"b.iota", {'\U0001d6ca', 0}, 1}, // MATHEMATICAL BOLD SMALL IOTA
	{"b.kappa", {'\U0001d6cb', 0}, 1}, // MATHEMATICAL BOLD SMALL KAPPA
	{"b.kappav", {'\U0001d6de', 0}, 1}, // MATHEMATICAL BOLD KAPPA SYMBOL
	{"b.lambda", {'\U0001d6cc', 0}, 1}, // MATHEMATICAL BOLD SMALL LAMDA
	{"b.mu", {'\U0001d6cd', 0}, 1}, // MATHEMATICAL BOLD SMALL MU
	{"b.nu", {'\U0001d6ce', 0}, 1}, // MATHEMATICAL BOLD SMALL NU
	{"b.omega", {'\U0001d6da', 0}, 1}, // MATHEMATICAL BOLD SMALL OMEGA
	{"b.phi", {'\U0001d6d7', 0}, 1}, // MATHEMATICAL BOLD SMALL PHI
	{"b.phiv", {'\U0001d6df', 0}, 1}, // MATHEMATICAL BOLD PHI SYMBOL
	{"b.pi", {'\U0001d6d1', 0}, 1}, // MATHEMATICAL BOLD SMALL PI
	{"b.piv", {'\U0001d6e1', 0}, 1}, // MATHEMATICAL BOLD PI SYMBOL
	{"b.psi", {'\U0001d6d9', 0}, 1}, // MATHEMATICAL BOLD SMALL PSI
	{"b.rho", {'\U0001d6d2', 0}, 1}, // MATHEMATICAL BOLD SMALL RHO
	{"b.rhov", {'\U0001d6e0', 0}, 1}, // MATHEMATICAL BOLD RHO SYMBOL
	{"b.sigma", {'\U0001d6d4', 0}, 1}, // MATHEMATICAL BOLD SMALL SIGMA
	{"b.sigmav", {'\U0001d6d3', 0}, 1}, // MATHEMATICAL BOLD SMALL FINAL SIGMA
	{"b.tau", {'\U0001d6d5', 0}, 1}, // MATHEMATICAL BOLD SMALL TAU
	{"b.thetas", {'\U0001d6c9', 0}, 1}, // MATHEMATICAL BOLD SMALL THETA
	{"b.thetav", {'\U0001d6dd', 0}, 1}, // MATHEMATICAL BOLD THETA SYMBOL
	{"b.upsi", {'\U0001d6d6', 0}, 1}, // MATHEMATICAL BOLD SMALL UPSILON
	{"b.xi", {'\U0001d6cf', 0}, 1}, // MATHEMATICAL BOLD SMALL XI
	{"b.zeta", {'\U0001d6c7', 0}, 1}, // MATHEMATICAL BOLD SMALL ZETA
	{"bNot", {'\u2aed', 0}, 1}, // REVERSED DOUBLE STROKE NOT SIGN
	{"backcong", {'\u224c', 0}, 1}, // ALL EQUAL TO
	{"backepsilon", {'\u03f6', 0}, 1}, // GREEK REVERSED LUNATE EPSILON SYMBOL
	{"backprime", {'\u2035', 0}, 1}, // REVERSED PRIME
	{"backsim", {'\u223d', 0}, 1}, // REVERSED TILDE
	{"backsimeq", {'\u22cd', 0}, 1}, // REVERSED TILDE EQUALS
	{"barV", {'\u2aea', 0}, 1}, // DOUBLE DOWN TACK
	{"barvee", {'\u22bd', 0}, 1}, // NOR
	{"barwed", {'\u2305', 0}, 1}, // PROJECTIVE
	{"barwedge", {'\u2305', 0}, 1}, // PROJECTIVE
	{"bbrk", {'\u23b5', 0}, 1}, // BOTTOM SQUARE BRACKET
	{"bbrktbrk", {'\u23b6', 0}, 1}, // BOTTOM SQUARE BRACKET OVER TOP SQUARE BRACKET
	{"bcong", {'\u224c', 0}, 1}, // ALL EQUAL TO
	{"bcy", {'\u0431', 0}, 1}, // CYRILLIC SMALL LETTER BE
	{"bdlhar", {'\u2961', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFT FROM BAR
	{"bdquo", {'\u201e', 0}, 1}, // DOUBLE LOW-9 QUOTATION MARK
	{"bdrhar", {'\u295d', 0}, 1}, // DOWNWARDS HARPOON WITH BARB RIGHT FROM BAR
	{"becaus", {'\u2235', 0}, 1}, // BECAUSE
	{"because", {'\u2235', 0}, 1}, // BECAUSE
	{"bemptyv", {'\u29b0', 0}, 1}, // REVERSED EMPTY SET
	{"bepsi", {'\u03f6', 0}, 1}, // GREEK REVERSED LUNATE EPSILON SYMBOL
	{"bernou", {'\u212c', 0}, 1}, // SCRIPT CAPITAL B
	{"beta", {'\u03b2', 0}, 1}, // GREEK SMALL LETTER BETA
	{"beth", {'\u2136', 0}, 1}, // BET SYMBOL
	{"between", {'\u226c', 0}, 1}, // BETWEEN
	{"bfr", {'\U0001d51f', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL B
	{"bgr", {'\u03b2', 0}, 1}, // GREEK SMALL LETTER BETA
	{"bigcap", {'\u22c2', 0}, 1}, // N-ARY INTERSECTION
	{"bigcirc", {'\u25ef', 0}, 1}, // LARGE CIRCLE
	{"bigcup", {'\u22c3', 0}, 1}, // N-ARY UNION
	{"bigodot", {'\u2a00', 0}, 1}, // N-ARY CIRCLED DOT OPERATOR
	{"bigoplus", {'\u2a01', 0}, 1}, // N-ARY CIRCLED PLUS OPERATOR
	{"bigotimes", {'\u2a02', 0}, 1}, // N-ARY CIRCLED TIMES OPERATOR
	{"bigsqcup", {'\u2a06', 0}, 1}, // N-ARY SQUARE UNION OPERATOR
	{"bigstar", {'\u2605', 0}, 1}, // BLACK STAR
	{"bigtriangledown", {'\u25bd', 0}, 1}, // WHITE DOWN-POINTING TRIANGLE
	{"bigtriangleup", {'\u25b3', 0}, 1}, // WHITE UP-POINTING TRIANGLE
	{"biguplus", {'\u2a04', 0}, 1}, // N-ARY UNION OPERATOR WITH PLUS
	{"bigvee", {'\u22c1', 0}, 1}, // N-ARY LOGICAL OR
	{"bigwedge", {'\u22c0', 0}, 1}, // N-ARY LOGICAL AND
	{"bkarow", {'\u290d', 0}, 1}, // RIGHTWARDS DOUBLE DASH ARROW
	{"blacklozenge", {'\u29eb', 0}, 1}, // BLACK LOZENGE
	{"blacksquare", {'\u25aa', 0}, 1}, // BLACK SMALL SQUARE
	{"blacktriangle", {'\u25b4', 0}, 1}, // BLACK UP-POINTING SMALL TRIANGLE
	{"blacktriangledown", {'\u25be', 0}, 1}, // BLACK DOWN-POINTING SMALL TRIANGLE
	{"blacktriangleleft", {'\u25c2', 0}, 1}, // BLACK LEFT-POINTING SMALL TRIANGLE
	{"blacktriangleright", {'\u25b8', 0}, 1}, // BLACK RIGHT-POINTING SMALL TRIANGLE
	{"blank", {'\u2423', 0}, 1}, // OPEN BOX
	{"bldhar", {'\u295e', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWN FROM BAR
	{"blk12", {'\u2592', 0}, 1}, // MEDIUM SHADE
	{"blk14", {'\u2591', 0}, 1}, // LIGHT SHADE
	{"blk34", {'\u2593', 0}, 1}, // DARK SHADE
	{"block", {'\u2588', 0}, 1}, // FULL BLOCK
	{"bluhar", {'\u295a', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UP FROM BAR
	{"bne", {'=', '\u20e5'}, 2}, // EQUALS SIGN with reverse slash
	{"bnequiv", {'\u2261', '\u20e5'}, 2}, // IDENTICAL TO with reverse slash
	{"bnot", {'\u2310', 0}, 1}, // REVERSED NOT SIGN
	{"bopf", {'\U0001d553', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL B
	{"bot", {'\u22a5', 0}, 1}, // UP TACK
	{"bottom", {'\u22a5', 0}, 1}, // UP TACK
	{"bowtie", {'\u22c8', 0}, 1}, // BOWTIE
	{"boxDL", {'\u2557', 0}, 1}, // BOX DRAWINGS DOUBLE DOWN AND LEFT
	{"boxDR", {'\u2554', 0}, 1}, // BOX DRAWINGS DOUBLE DOWN AND RIGHT
	{"boxDl", {'\u2556', 0}, 1}, // BOX DRAWINGS DOWN DOUBLE AND LEFT SINGLE
	{"boxDr", {'\u2553', 0}, 1}, // BOX DRAWINGS DOWN DOUBLE AND RIGHT SINGLE
	{"boxH", {'\u2550', 0}, 1}, // BOX DRAWINGS DOUBLE HORIZONTAL
	{"boxHD", {'\u2566', 0}, 1}, // BOX DRAWINGS DOUBLE DOWN AND HORIZONTAL
	{"boxHU", {'\u2569', 0}, 1}, // BOX DRAWINGS DOUBLE UP AND HORIZONTAL
	{"boxHd", {'\u2564', 0}, 1}, // BOX DRAWINGS DOWN SINGLE AND HORIZONTAL DOUBLE
	{"boxHu", {'\u2567', 0}, 1}, // BOX DRAWINGS UP SINGLE AND HORIZONTAL DOUBLE
	{"boxUL", {'\u255d', 0}, 1}, // BOX DRAWINGS DOUBLE UP AND LEFT
	{"boxUR", {'\u255a', 0}, 1}, // BOX DRAWINGS DOUBLE UP AND RIGHT
	{"boxUl", {'\u255c', 0}, 1}, // BOX DRAWINGS UP DOUBLE AND LEFT SINGLE
	{"boxUr", {'\u2559', 0}, 1}, // BOX DRAWINGS UP DOUBLE AND RIGHT SINGLE
	{"boxV", {'\u2551', 0}, 1}, // BOX DRAWINGS DOUBLE VERTICAL
	{"boxVH", {'\u256c', 0}, 1}, // BOX DRAWINGS DOUBLE VERTICAL AND HORIZONTAL
	{"boxVL", {'\u2563', 0}, 1}, // BOX DRAWINGS DOUBLE VERTICAL AND LEFT
	{"boxVR", {'\u2560', 0}, 1}, // BOX DRAWINGS DOUBLE VERTICAL AND RIGHT
	{"boxVh", {'\u256b', 0}, 1}, // BOX DRAWINGS VERTICAL DOUBLE AND HORIZONTAL SINGLE
	{"boxVl", {'\u2562', 0}, 1}, // BOX DRAWINGS VERTICAL DOUBLE AND LEFT SINGLE
	{"boxVr", {'\u255f', 0}, 1}, // BOX DRAWINGS VERTICAL DOUBLE AND RIGHT SINGLE
	{"boxbox", {'\u29c9', 0}, 1}, // TWO JOINED SQUARES
	{"boxdL", {'\u2555', 0}, 1}, // BOX DRAWINGS DOWN SINGLE AND LEFT DOUBLE
	{"boxdR", {'\u2552', 0}, 1}, // BOX DRAWINGS DOWN SINGLE AND RIGHT DOUBLE
	{"boxdl", {'\u2510', 0}, 1}, // BOX DRAWINGS LIGHT DOWN AND LEFT
	{"boxdr", {'\u250c', 0}, 1}, // BOX DRAWINGS LIGHT DOWN AND RIGHT
	{"boxh", {'\u2500', 0}, 1}, // BOX DRAWINGS LIGHT HORIZONTAL
	{"boxhD", {'\u2565', 0}, 1}, // BOX DRAWINGS DOWN DOUBLE AND HORIZONTAL SINGLE
	{"boxhU", {'\u2568', 0}, 1}, // BOX DRAWINGS UP DOUBLE AND HORIZONTAL SINGLE
	{"boxhd", {'\u252c', 0}, 1}, // BOX DRAWINGS LIGHT DOWN AND HORIZONTAL
	{"boxhu", {'\u2534', 0}, 1}, // BOX DRAWINGS LIGHT UP AND HORIZONTAL
	{"boxminus", {'\u229f', 0}, 1}, // SQUARED MINUS
	{"boxplus", {'\u229e', 0}, 1}, // SQUARED PLUS
	{"boxtimes", {'\u22a0', 0}, 1}, // SQUARED TIMES
	{"boxuL", {'\u255b', 0}, 1}, // BOX DRAWINGS UP SINGLE AND LEFT DOUBLE
	{"boxuR", {'\u2558', 0}, 1}, // BOX DRAWINGS UP SINGLE AND RIGHT DOUBLE
	{"boxul", {'\u2518', 0}, 1}, // BOX DRAWINGS LIGHT UP AND LEFT
	{"boxur", {'\u2514', 0}, 1}, // BOX DRAWINGS LIGHT UP AND RIGHT
	{"boxv", {'\u2502', 0}, 1}, // BOX DRAWINGS LIGHT VERTICAL
	{"boxvH", {'\u256a', 0}, 1}, // BOX DRAWINGS VERTICAL SINGLE AND HORIZONTAL DOUBLE
	{"boxvL", {'\u2561', 0}, 1}, // BOX DRAWINGS VERTICAL SINGLE AND LEFT DOUBLE
	{"boxvR", {'\u255e', 0}, 1}, // BOX DRAWINGS VERTICAL SINGLE AND RIGHT DOUBLE
	{"boxvh", {'\u253c', 0}, 1}, // BOX DRAWINGS LIGHT VERTICAL AND HORIZONTAL
	{"boxvl", {'\u2524', 0}, 1}, // BOX DRAWINGS LIGHT VERTICAL AND LEFT
	{"boxvr", {'\u251c', 0}, 1}, // BOX DRAWINGS LIGHT VERTICAL AND RIGHT
	{"bprime", {'\u2035', 0}, 1}, // REVERSED PRIME
	{"brdhar", {'\u295f', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWN FROM BAR
	{"breve", {'\u02d8', 0}, 1}, // BREVE
	{"bruhar", {'\u295b', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UP FROM BAR
	{"brvbar", {'¦', 0}, 1}, // BROKEN BAR
	{"bscr", {'\U0001d4b7', 0}, 1}, // MATHEMATICAL SCRIPT SMALL B
	{"bsemi", {'\u204f', 0}, 1}, // REVERSED SEMICOLON
	{"bsim", {'\u223d', 0}, 1}, // REVERSED TILDE
	{"bsime", {'\u22cd', 0}, 1}, // REVERSED TILDE EQUALS
	{"bsol", {'\\', 0}, 1}, // REVERSE SOLIDUS
	{"bsolb", {'\u29c5', 0}, 1}, // SQUARED FALLING DIAGONAL SLASH
	{"bsolhsub", {'\u27c8', 0}, 1}, // REVERSE SOLIDUS PRECEDING SUBSET
	{"btimes", {'\u2a32', 0}, 1}, // SEMIDIRECT PRODUCT WITH BOTTOM CLOSED
	{"bulhar", {'\u2960', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFT FROM BAR
	{"bull", {'\u2022', 0}, 1}, // BULLET
	{"bullet", {'\u2022', 0}, 1}, // BULLET
	{"bump", {'\u224e', 0}, 1}, // GEOMETRICALLY EQUIVALENT TO
	{"bumpE", {'\u2aae', 0}, 1}, // EQUALS SIGN WITH BUMPY ABOVE
	{"bumpe", {'\u224f', 0}, 1}, // DIFFERENCE BETWEEN
	{"bumpeq", {'\u224f', 0}, 1}, // DIFFERENCE BETWEEN
	{"burhar", {'\u295c', 0}, 1}, // UPWARDS HARPOON WITH BARB RIGHT FROM BAR
	{"cacute", {'\u0107', 0}, 1}, // LATIN SMALL LETTER C WITH ACUTE
	{"cap", {'\u2229', 0}, 1}, // INTERSECTION
	{"capand", {'\u2a44', 0}, 1}, // INTERSECTION WITH LOGICAL AND
	{"capbrcup", {'\u2a49', 0}, 1}, // INTERSECTION ABOVE BAR ABOVE UNION
	{"capcap", {'\u2a4b', 0}, 1}, // INTERSECTION BESIDE AND JOINED WITH INTERSECTION
	{"capcup", {'\u2a47', 0}, 1}, // INTERSECTION ABOVE UNION
	{"capdot", {'\u2a40', 0}, 1}, // INTERSECTION WITH DOT
	{"capint", {'\u2a19', 0}, 1}, // INTEGRAL WITH INTERSECTION
	{"caps", {'\u2229', '\ufe00'}, 2}, // INTERSECTION with serifs
	{"caret", {'\u2041', 0}, 1}, // CARET INSERTION POINT
	{"caron", {'\u02c7', 0}, 1}, // CARON
	{"ccaps", {'\u2a4d', 0}, 1}, // CLOSED INTERSECTION WITH SERIFS
	{"ccaron", {'\u010d', 0}, 1}, // LATIN SMALL LETTER C WITH CARON
	{"ccedil", {'ç', 0}, 1}, // LATIN SMALL LETTER C WITH CEDILLA
	{"ccirc", {'\u0109', 0}, 1}, // LATIN SMALL LETTER C WITH CIRCUMFLEX
	{"ccups", {'\u2a4c', 0}, 1}, // CLOSED UNION WITH SERIFS
	{"ccupssm", {'\u2a50', 0}, 1}, // CLOSED UNION WITH SERIFS AND SMASH PRODUCT
	{"cdot", {'\u010b', 0}, 1}, // LATIN SMALL LETTER C WITH DOT ABOVE
	{"cedil", {'¸', 0}, 1}, // CEDILLA
	{"cemptyv", {'\u29b2', 0}, 1}, // EMPTY SET WITH SMALL CIRCLE ABOVE
	{"cent", {'¢', 0}, 1}, // CENT SIGN
	{"centerdot", {'·', 0}, 1}, // MIDDLE DOT
	{"cfr", {'\U0001d520', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL C
	{"chcy", {'\u0447', 0}, 1}, // CYRILLIC SMALL LETTER CHE
	{"check", {'\u2713', 0}, 1}, // CHECK MARK
	{"checkmark", {'\u2713', 0}, 1}, // CHECK MARK
	{"chi", {'\u03c7', 0}, 1}, // GREEK SMALL LETTER CHI
	{"cir", {'\u25cb', 0}, 1}, // WHITE CIRCLE
	{"cirE", {'\u29c3', 0}, 1}, // CIRCLE WITH TWO HORIZONTAL STROKES TO THE RIGHT
	{"cirb", {'\u29c7', 0}, 1}, // SQUARED SMALL CIRCLE
	{"circ", {'\u02c6', 0}, 1}, // MODIFIER LETTER CIRCUMFLEX ACCENT
	{"circeq", {'\u2257', 0}, 1}, // RING EQUAL TO
	{"circlearrowleft", {'\u21ba', 0}, 1}, // ANTICLOCKWISE OPEN CIRCLE ARROW
	{"circlearrowright", {'\u21bb', 0}, 1}, // CLOCKWISE OPEN CIRCLE ARROW
	{"circledR", {'®', 0}, 1}, // REGISTERED SIGN
	{"circledS", {'\u24c8', 0}, 1}, // CIRCLED LATIN CAPITAL LETTER S
	{"circledast", {'\u229b', 0}, 1}, // CIRCLED ASTERISK OPERATOR
	{"circledcirc", {'\u229a', 0}, 1}, // CIRCLED RING OPERATOR
	{"circleddash", {'\u229d', 0}, 1}, // CIRCLED DASH
	{"cirdarr", {'\u29ec', 0}, 1}, // WHITE CIRCLE WITH DOWN ARROW
	{"cire", {'\u2257', 0}, 1}, // RING EQUAL TO
	{"cirerr", {'\u29f2', 0}, 1}, // ERROR-BARRED WHITE CIRCLE
	{"cirfdarr", {'\u29ed', 0}, 1}, // BLACK CIRCLE WITH DOWN ARROW
	{"cirferr", {'\u29f3', 0}, 1}, // ERROR-BARRED BLACK CIRCLE
	{"cirfnint", {'\u2a10', 0}, 1}, // CIRCULATION FUNCTION
	{"cirmid", {'\u2aef', 0}, 1}, // VERTICAL LINE WITH CIRCLE ABOVE
	{"cirscir", {'\u29c2', 0}, 1}, // CIRCLE WITH SMALL CIRCLE TO THE RIGHT
	{"closur", {'\u2050', 0}, 1}, // CLOSE UP
	{"clubs", {'\u2663', 0}, 1}, // BLACK CLUB SUIT
	{"clubsuit", {'\u2663', 0}, 1}, // BLACK CLUB SUIT
	{"colon", {':', 0}, 1}, // COLON
	{"colone", {'\u2254', 0}, 1}, // COLON EQUALS
	{"coloneq", {'\u2254', 0}, 1}, // COLON EQUALS
	{"comma", {',', 0}, 1}, // COMMA
	{"commat", {'@', 0}, 1}, // COMMERCIAL AT
	{"comp", {'\u2201', 0}, 1}, // COMPLEMENT
	{"compfn", {'\u2218', 0}, 1}, // RING OPERATOR
	{"complement", {'\u2201', 0}, 1}, // COMPLEMENT
	{"complexes", {'\u2102', 0}, 1}, // DOUBLE-STRUCK CAPITAL C
	{"cong", {'\u2245', 0}, 1}, // APPROXIMATELY EQUAL TO
	{"congdot", {'\u2a6d', 0}, 1}, // CONGRUENT WITH DOT ABOVE
	{"conint", {'\u222e', 0}, 1}, // CONTOUR INTEGRAL
	{"copf", {'\U0001d554', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL C
	{"coprod", {'\u2210', 0}, 1}, // N-ARY COPRODUCT
	{"copy", {'©', 0}, 1}, // COPYRIGHT SIGN
	{"copysr", {'\u2117', 0}, 1}, // SOUND RECORDING COPYRIGHT
	{"crarr", {'\u21b5', 0}, 1}, // DOWNWARDS ARROW WITH CORNER LEFTWARDS
	{"cross", {'\u2717', 0}, 1}, // BALLOT X
	{"cscr", {'\U0001d4b8', 0}, 1}, // MATHEMATICAL SCRIPT SMALL C
	{"csub", {'\u2acf', 0}, 1}, // CLOSED SUBSET
	{"csube", {'\u2ad1', 0}, 1}, // CLOSED SUBSET OR EQUAL TO
	{"csup", {'\u2ad0', 0}, 1}, // CLOSED SUPERSET
	{"csupe", {'\u2ad2', 0}, 1}, // CLOSED SUPERSET OR EQUAL TO
	{"ctdot", {'\u22ef', 0}, 1}, // MIDLINE HORIZONTAL ELLIPSIS
	{"cudarrl", {'\u2938', 0}, 1}, // RIGHT-SIDE ARC CLOCKWISE ARROW
	{"cudarrr", {'\u2935', 0}, 1}, // ARROW POINTING RIGHTWARDS THEN CURVING DOWNWARDS
	{"cuepr", {'\u22de', 0}, 1}, // EQUAL TO OR PRECEDES
	{"cuesc", {'\u22df', 0}, 1}, // EQUAL TO OR SUCCEEDS
	{"cularr", {'\u21b6', 0}, 1}, // ANTICLOCKWISE TOP SEMICIRCLE ARROW
	{"cularrp", {'\u293d', 0}, 1}, // TOP ARC ANTICLOCKWISE ARROW WITH PLUS
	{"cup", {'\u222a', 0}, 1}, // UNION
	{"cupbrcap", {'\u2a48', 0}, 1}, // UNION ABOVE BAR ABOVE INTERSECTION
	{"cupcap", {'\u2a46', 0}, 1}, // UNION ABOVE INTERSECTION
	{"cupcup", {'\u2a4a', 0}, 1}, // UNION BESIDE AND JOINED WITH UNION
	{"cupdot", {'\u228d', 0}, 1}, // MULTISET MULTIPLICATION
	{"cupint", {'\u2a1a', 0}, 1}, // INTEGRAL WITH UNION
	{"cupor", {'\u2a45', 0}, 1}, // UNION WITH LOGICAL OR
	{"cupre", {'\u227c', 0}, 1}, // PRECEDES OR EQUAL TO
	{"cups", {'\u222a', '\ufe00'}, 2}, // UNION with serifs
	{"curarr", {'\u21b7', 0}, 1}, // CLOCKWISE TOP SEMICIRCLE ARROW
	{"curarrm", {'\u293c', 0}, 1}, // TOP ARC CLOCKWISE ARROW WITH MINUS
	{"curlyeqprec", {'\u22de', 0}, 1}, // EQUAL TO OR PRECEDES
	{"curlyeqsucc", {'\u22df', 0}, 1}, // EQUAL TO OR SUCCEEDS
	{"curlyvee", {'\u22ce', 0}, 1}, // CURLY LOGICAL OR
	{"curlywedge", {'\u22cf', 0}, 1}, // CURLY LOGICAL AND
	{"curren", {'¤', 0}, 1}, // CURRENCY SIGN
	{"curvearrowleft", {'\u21b6', 0}, 1}, // ANTICLOCKWISE TOP SEMICIRCLE ARROW
	{"curvearrowright", {'\u21b7', 0}, 1}, // CLOCKWISE TOP SEMICIRCLE ARROW
	{"cuvee", {'\u22ce', 0}, 1}, // CURLY LOGICAL OR
	{"cuwed", {'\u22cf', 0}, 1}, // CURLY LOGICAL AND
	{"cwconint", {'\u2232', 0}, 1}, // CLOCKWISE CONTOUR INTEGRAL
	{"cwint", {'\u2231', 0}, 1}, // CLOCKWISE INTEGRAL
	{"cylcty", {'\u232d', 0}, 1}, // CYLINDRICITY
	{"dAarr", {'\u290b', 0}, 1}, // DOWNWARDS TRIPLE ARROW
	{"dArr", {'\u21d3', 0}, 1}, // DOWNWARDS DOUBLE ARROW
	{"dHar", {'\u2965', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFT BESIDE DOWNWARDS HARPOON WITH BARB RIGHT
	{"dagger", {'\u2020', 0}, 1}, // DAGGER
	{"dalembrt", {'\u29e0', 0}, 1}, // SQUARE WITH CONTOURED OUTLINE
	{"daleth", {'\u2138', 0}, 1}, // DALET SYMBOL
	{"darr", {'\u2193', 0}, 1}, // DOWNWARDS ARROW
	{"darr2", {'\u21ca', 0}, 1}, // DOWNWARDS PAIRED ARROWS
	{"darrb", {'\u2913', 0}, 1}, // DOWNWARDS ARROW TO BAR
	{"darrln", {'\u2908', 0}, 1}, // DOWNWARDS ARROW WITH HORIZONTAL STROKE
	{"dash", {'\u2010', 0}, 1}, // HYPHEN
	{"dashV", {'\u2ae3', 0}, 1}, // DOUBLE VERTICAL BAR LEFT TURNSTILE
	{"dashv", {'\u22a3', 0}, 1}, // LEFT TACK
	{"dbkarow", {'\u290f', 0}, 1}, // RIGHTWARDS TRIPLE DASH ARROW
	{"dblac", {'\u02dd', 0}, 1}, // DOUBLE ACUTE ACCENT
	{"dcaron", {'\u010f', 0}, 1}, // LATIN SMALL LETTER D WITH CARON
	{"dcy", {'\u0434', 0}, 1}, // CYRILLIC SMALL LETTER DE
	{"dd", {'\u2146', 0}, 1}, // DOUBLE-STRUCK ITALIC SMALL D
	{"ddagger", {'\u2021', 0}, 1}, // DOUBLE DAGGER
	{"ddarr", {'\u21ca', 0}, 1}, // DOWNWARDS PAIRED ARROWS
	{"ddotseq", {'\u2a77', 0}, 1}, // EQUALS SIGN WITH TWO DOTS ABOVE AND TWO DOTS BELOW
	{"deg", {'°', 0}, 1}, // DEGREE SIGN
	{"delta", {'\u03b4', 0}, 1}, // GREEK SMALL LETTER DELTA
	{"demptyv", {'\u29b1', 0}, 1}, // EMPTY SET WITH OVERBAR
	{"dfisht", {'\u297f', 0}, 1}, // DOWN FISH TAIL
	{"dfr", {'\U0001d521', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL D
	{"dgr", {'\u03b4', 0}, 1}, // GREEK SMALL LETTER DELTA
	{"dharl", {'\u21c3', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFTWARDS
	{"dharr", {'\u21c2', 0}, 1}, // DOWNWARDS HARPOON WITH BARB RIGHTWARDS
	{"diam", {'\u22c4', 0}, 1}, // DIAMOND OPERATOR
	{"diamdarr", {'\u29ea', 0}, 1}, // BLACK DIAMOND WITH DOWN ARROW
	{"diamerr", {'\u29f0', 0}, 1}, // ERROR-BARRED WHITE DIAMOND
	{"diamerrf", {'\u29f1', 0}, 1}, // ERROR-BARRED BLACK DIAMOND
	{"diamond", {'\u22c4', 0}, 1}, // DIAMOND OPERATOR
	{"diamondsuit", {'\u2666', 0}, 1}, // BLACK DIAMOND SUIT
	{"diams", {'\u2666', 0}, 1}, // BLACK DIAMOND SUIT
	{"die", {'¨', 0}, 1}, // DIAERESIS
	{"digamma", {'\u03dd', 0}, 1}, // GREEK SMALL LETTER DIGAMMA
	{"disin", {'\u22f2', 0}, 1}, // ELEMENT OF WITH LONG HORIZONTAL STROKE
	{"div", {'÷', 0}, 1}, // DIVISION SIGN
	{"divide", {'÷', 0}, 1}, // DIVISION SIGN
	{"divideontimes", {'\u22c7', 0}, 1}, // DIVISION TIMES
	{"divonx", {'\u22c7', 0}, 1}, // DIVISION TIMES
	{"djcy", {'\u0452', 0}, 1}, // CYRILLIC SMALL LETTER DJE
	{"dlarr", {'\u2199', 0}, 1}, // SOUTH WEST ARROW
	{"dlcorn", {'\u231e', 0}, 1}, // BOTTOM LEFT CORNER
	{"dlcrop", {'\u230d', 0}, 1}, // BOTTOM LEFT CROP
	{"dlharb", {'\u2959', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFT TO BAR
	{"dollar", {'$', 0}, 1}, // DOLLAR SIGN
	{"dopf", {'\U0001d555', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL D
	{"dot", {'\u02d9', 0}, 1}, // DOT ABOVE
	{"doteq", {'\u2250', 0}, 1}, // APPROACHES THE LIMIT
	{"doteqdot", {'\u2251', 0}, 1}, // GEOMETRICALLY EQUAL TO
	{"dotminus", {'\u2238', 0}, 1}, // DOT MINUS
	{"dotplus", {'\u2214', 0}, 1}, // DOT PLUS
	{"dotsquare", {'\u22a1', 0}, 1}, // SQUARED DOT OPERATOR
	{"doublebarwedge", {'\u2306', 0}, 1}, // PERSPECTIVE
	{"downarrow", {'\u2193', 0}, 1}, // DOWNWARDS ARROW
	{"downdownarrows", {'\u21ca', 0}, 1}, // DOWNWARDS PAIRED ARROWS
	{"downharpoonleft", {'\u21c3', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFTWARDS
	{"downharpoonright", {'\u21c2', 0}, 1}, // DOWNWARDS HARPOON WITH BARB RIGHTWARDS
	{"drarr", {'\u2198', 0}, 1}, // SOUTH EAST ARROW
	{"drbkarow", {'\u2910', 0}, 1}, // RIGHTWARDS TWO-HEADED TRIPLE DASH ARROW
	{"drcorn", {'\u231f', 0}, 1}, // BOTTOM RIGHT CORNER
	{"drcrop", {'\u230c', 0}, 1}, // BOTTOM RIGHT CROP
	{"drharb", {'\u2955', 0}, 1}, // DOWNWARDS HARPOON WITH BARB RIGHT TO BAR
	{"dscr", {'\U0001d4b9', 0}, 1}, // MATHEMATICAL SCRIPT SMALL D
	{"dscy", {'\u0455', 0}, 1}, // CYRILLIC SMALL LETTER DZE
	{"dsol", {'\u29f6', 0}, 1}, // SOLIDUS WITH OVERBAR
	{"dstrok", {'\u0111', 0}, 1}, // LATIN SMALL LETTER D WITH STROKE
	{"dtdot", {'\u22f1', 0}, 1}, // DOWN RIGHT DIAGONAL ELLIPSIS
	{"dtri", {'\u25bf', 0}, 1}, // WHITE DOWN-POINTING SMALL TRIANGLE
	{"dtrif", {'\u25be', 0}, 1}, // BLACK DOWN-POINTING SMALL TRIANGLE
	{"dtrilf", {'\u29e8', 0}, 1}, // DOWN-POINTING TRIANGLE WITH LEFT HALF BLACK
	{"dtrirf", {'\u29e9', 0}, 1}, // DOWN-POINTING TRIANGLE WITH RIGHT HALF BLACK
	{"duarr", {'\u21f5', 0}, 1}, // DOWNWARDS ARROW LEFTWARDS OF UPWARDS ARROW
	{"duhar", {'\u296f', 0}, 1}, // DOWNWARDS HARPOON WITH BARB LEFT BESIDE UPWARDS HARPOON WITH BARB RIGHT
	{"dumap", {'\u29df', 0}, 1}, // DOUBLE-ENDED MULTIMAP
	{"dwangle", {'\u29a6', 0}, 1}, // OBLIQUE ANGLE OPENING UP
	{"dzcy", {'\u045f', 0}, 1}, // CYRILLIC SMALL LETTER DZHE
	{"dzigrarr", {'\u27ff', 0}, 1}, // LONG RIGHTWARDS SQUIGGLE ARROW
	{"eDDot", {'\u2a77', 0}, 1}, // EQUALS SIGN WITH TWO DOTS ABOVE AND TWO DOTS BELOW
	{"eDot", {'\u2251', 0}, 1}, // GEOMETRICALLY EQUAL TO
	{"eacgr", {'\u03ad', 0}, 1}, // GREEK SMALL LETTER EPSILON WITH TONOS
	{"eacute", {'é', 0}, 1}, // LATIN SMALL LETTER E WITH ACUTE
	{"easter", {'\u2a6e', 0}, 1}, // EQUALS WITH ASTERISK
	{"ecaron", {'\u011b', 0}, 1}, // LATIN SMALL LETTER E WITH CARON
	{"ecir", {'\u2256', 0}, 1}, // RING IN EQUAL TO
	{"ecirc", {'ê', 0}, 1}, // LATIN SMALL LETTER E WITH CIRCUMFLEX
	{"ecolon", {'\u2255', 0}, 1}, // EQUALS COLON
	{"ecy", {'\u044d', 0}, 1}, // CYRILLIC SMALL LETTER E
	{"edot", {'\u0117', 0}, 1}, // LATIN SMALL LETTER E WITH DOT ABOVE
	{"ee", {'\u2147', 0}, 1}, // DOUBLE-STRUCK ITALIC SMALL E
	{"eeacgr", {'\u03ae', 0}, 1}, // GREEK SMALL LETTER ETA WITH TONOS
	{"eegr", {'\u03b7', 0}, 1}, // GREEK SMALL LETTER ETA
	{"efDot", {'\u2252', 0}, 1}, // APPROXIMATELY EQUAL TO OR THE IMAGE OF
	{"efr", {'\U0001d522', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL E
	{"eg", {'\u2a9a', 0}, 1}, // DOUBLE-LINE EQUAL TO OR GREATER-THAN
	{"egr", {'\u03b5', 0}, 1}, // GREEK SMALL LETTER EPSILON
	{"egrave", {'è', 0}, 1}, // LATIN SMALL LETTER E WITH GRAVE
	{"egs", {'\u2a96', 0}, 1}, // SLANTED EQUAL TO OR GREATER-THAN
	{"egsdot", {'\u2a98', 0}, 1}, // SLANTED EQUAL TO OR GREATER-THAN WITH DOT INSIDE
	{"el", {'\u2a99', 0}, 1}, // DOUBLE-LINE EQUAL TO OR LESS-THAN
	{"elinters", {'\u23e7', 0}, 1}, // ELECTRICAL INTERSECTION
	{"ell", {'\u2113', 0}, 1}, // SCRIPT SMALL L
	{"els", {'\u2a95', 0}, 1}, // SLANTED EQUAL TO OR LESS-THAN
	{"elsdot", {'\u2a97', 0}, 1}, // SLANTED EQUAL TO OR LESS-THAN WITH DOT INSIDE
	{"emacr", {'\u0113', 0}, 1}, // LATIN SMALL LETTER E WITH MACRON
	{"empty", {'\u2205', 0}, 1}, // EMPTY SET
	{"emptyset", {'\u2205', 0}, 1}, // EMPTY SET
	{"emptyv", {'\u2205', 0}, 1}, // EMPTY SET
	{"emsp", {'\u2003', 0}, 1}, // EM SPACE
	{"emsp13", {'\u2004', 0}, 1}, // THREE-PER-EM SPACE
	{"emsp14", {'\u2005', 0}, 1}, // FOUR-PER-EM SPACE
	{"eng", {'\u014b', 0}, 1}, // LATIN SMALL LETTER ENG
	{"ensp", {'\u2002', 0}, 1}, // EN SPACE
	{"eogon", {'\u0119', 0}, 1}, // LATIN SMALL LETTER E WITH OGONEK
	{"eopf", {'\U0001d556', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL E
	{"epar", {'\u22d5', 0}, 1}, // EQUAL AND PARALLEL TO
	{"eparsl", {'\u29e3', 0}, 1}, // EQUALS SIGN AND SLANTED PARALLEL
	{"eplus", {'\u2a71', 0}, 1}, // EQUALS SIGN ABOVE PLUS SIGN
	{"epsi", {'\u03b5', 0}, 1}, // GREEK SMALL LETTER EPSILON
	{"epsilon", {'\u03b5', 0}, 1}, // GREEK SMALL LETTER EPSILON
	{"epsis", {'\u03f5', 0}, 1}, // GREEK LUNATE EPSILON SYMBOL
	{"epsiv", {'\u03f5', 0}, 1}, // GREEK LUNATE EPSILON SYMBOL
	{"eqcirc", {'\u2256', 0}, 1}, // RING IN EQUAL TO
	{"eqcolon", {'\u2255', 0}, 1}, // EQUALS COLON
	{"eqeq", {'\u2a75', 0}, 1}, // TWO CONSECUTIVE EQUALS SIGNS
	{"eqsim", {'\u2242', 0}, 1}, // MINUS TILDE
	{"eqslantgtr", {'\u2a96', 0}, 1}, // SLANTED EQUAL TO OR GREATER-THAN
	{"eqslantless", {'\u2a95', 0}, 1}, // SLANTED EQUAL TO OR LESS-THAN
	{"equals", {'=', 0}, 1}, // EQUALS SIGN
	{"equest", {'\u225f', 0}, 1}, // QUESTIONED EQUAL TO
	{"equiv", {'\u2261', 0}, 1}, // IDENTICAL TO
	{"equivDD", {'\u2a78', 0}, 1}, // EQUIVALENT WITH FOUR DOTS ABOVE
	{"eqvparsl", {'\u29e5', 0}, 1}, // IDENTICAL TO AND SLANTED PARALLEL
	{"erDot", {'\u2253', 0}, 1}, // IMAGE OF OR APPROXIMATELY EQUAL TO
	{"erarr", {'\u2971', 0}, 1}, // EQUALS SIGN ABOVE RIGHTWARDS ARROW
	{"escr", {'\u212f', 0}, 1}, // SCRIPT SMALL E
	{"esdot", {'\u2250', 0}, 1}, // APPROACHES THE LIMIT
	{"esim", {'\u2242', 0}, 1}, // MINUS TILDE
	{"eta", {'\u03b7', 0}, 1}, // GREEK SMALL LETTER ETA
	{"eth", {'ð', 0}, 1}, // LATIN SMALL LETTER ETH
	{"euml", {'ë', 0}, 1}, // LATIN SMALL LETTER E WITH DIAERESIS
	{"euro", {'\u20ac', 0}, 1}, // EURO SIGN
	{"excl", {'!', 0}, 1}, // EXCLAMATION MARK
	{"exist", {'\u2203', 0}, 1}, // THERE EXISTS
	{"expectation", {'\u2130', 0}, 1}, // SCRIPT CAPITAL E
	{"exponentiale", {'\u2147', 0}, 1}, // DOUBLE-STRUCK ITALIC SMALL E
	{"fallingdotseq", {'\u2252', 0}, 1}, // APPROXIMATELY EQUAL TO OR THE IMAGE OF
	{"fbowtie", {'\u29d3', 0}, 1}, // BLACK BOWTIE
	{"fcy", {'\u0444', 0}, 1}, // CYRILLIC SMALL LETTER EF
	{"fdiag", {'\u2572', 0}, 1}, // BOX DRAWINGS LIGHT DIAGONAL UPPER LEFT TO LOWER RIGHT
	{"fdiordi", {'\u292c', 0}, 1}, // FALLING DIAGONAL CROSSING RISING DIAGONAL
	{"fdonearr", {'\u292f', 0}, 1}, // FALLING DIAGONAL CROSSING NORTH EAST ARROW
	{"female", {'\u2640', 0}, 1}, // FEMALE SIGN
	{"ffilig", {'\ufb03', 0}, 1}, // LATIN SMALL LIGATURE FFI
	{"fflig", {'\ufb00', 0}, 1}, // LATIN SMALL LIGATURE FF
	{"ffllig", {'\ufb04', 0}, 1}, // LATIN SMALL LIGATURE FFL
	{"ffr", {'\U0001d523', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL F
	{"fhrglass", {'\u29d7', 0}, 1}, // BLACK HOURGLASS
	{"filig", {'\ufb01', 0}, 1}, // LATIN SMALL LIGATURE FI
	{"fjlig", {'f', 'j'}, 2}, // fj ligature
	{"flat", {'\u266d', 0}, 1}, // MUSIC FLAT SIGN
	{"fllig", {'\ufb02', 0}, 1}, // LATIN SMALL LIGATURE FL
	{"fltns", {'\u25b1', 0}, 1}, // WHITE PARALLELOGRAM
	{"fnof", {'\u0192', 0}, 1}, // LATIN SMALL LETTER F WITH HOOK
	{"fopf", {'\U0001d557', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL F
	{"forall", {'\u2200', 0}, 1}, // FOR ALL
	{"fork", {'\u22d4', 0}, 1}, // PITCHFORK
	{"forkv", {'\u2ad9', 0}, 1}, // ELEMENT OF OPENING DOWNWARDS
	{"fpartint", {'\u2a0d', 0}, 1}, // FINITE PART INTEGRAL
	{"frac12", {'½', 0}, 1}, // VULGAR FRACTION ONE HALF
	{"frac13", {'\u2153', 0}, 1}, // VULGAR FRACTION ONE THIRD
	{"frac14", {'¼', 0}, 1}, // VULGAR FRACTION ONE QUARTER
	{"frac15", {'\u2155', 0}, 1}, // VULGAR FRACTION ONE FIFTH
	{"frac16", {'\u2159', 0}, 1}, // VULGAR FRACTION ONE SIXTH
	{"frac18", {'\u215b', 0}, 1}, // VULGAR FRACTION ONE EIGHTH
	{"frac23", {'\u2154', 0}, 1}, // VULGAR FRACTION TWO THIRDS
	{"frac25", {'\u2156', 0}, 1}, // VULGAR FRACTION TWO FIFTHS
	{"frac34", {'¾', 0}, 1}, // VULGAR FRACTION THREE QUARTERS
	{"frac35", {'\u2157', 0}, 1}, // VULGAR FRACTION THREE FIFTHS
	{"frac38", {'\u215c', 0}, 1}, // VULGAR FRACTION THREE EIGHTHS
	{"frac45", {'\u2158', 0}, 1}, // VULGAR FRACTION FOUR FIFTHS
	{"frac56", {'\u215a', 0}, 1}, // VULGAR FRACTION FIVE SIXTHS
	{"frac58", {'\u215d', 0}, 1}, // VULGAR FRACTION FIVE EIGHTHS
	{"frac78", {'\u215e', 0}, 1}, // VULGAR FRACTION SEVEN EIGHTHS
	{"frasl", {'\u2044', 0}, 1}, // FRACTION SLASH
	{"frown", {'\u2322', 0}, 1}, // FROWN
	{"fscr", {'\U0001d4bb', 0}, 1}, // MATHEMATICAL SCRIPT SMALL F
	{"gE", {'\u2267', 0}, 1}, // GREATER-THAN OVER EQUAL TO
	{"gEl", {'\u2a8c', 0}, 1}, // GREATER-THAN ABOVE DOUBLE-LINE EQUAL ABOVE LESS-THAN
	{"gacute", {'\u01f5', 0}, 1}, // LATIN SMALL LETTER G WITH ACUTE
	{"gamma", {'\u03b3', 0}, 1}, // GREEK SMALL LETTER GAMMA
	{"gammad", {'\u03dd', 0}, 1}, // GREEK SMALL LETTER DIGAMMA
	{"gap", {'\u2a86', 0}, 1}, // GREATER-THAN OR APPROXIMATE
	{"gbreve", {'\u011f', 0}, 1}, // LATIN SMALL LETTER G WITH BREVE
	{"gcedil", {'\u0123', 0}, 1}, // LATIN SMALL LETTER G WITH CEDILLA
	{"gcirc", {'\u011d', 0}, 1}, // LATIN SMALL LETTER G WITH CIRCUMFLEX
	{"gcy", {'\u0433', 0}, 1}, // CYRILLIC SMALL LETTER GHE
	{"gdot", {'\u0121', 0}, 1}, // LATIN SMALL LETTER G WITH DOT ABOVE
	{"ge", {'\u2265', 0}, 1}, // GREATER-THAN OR EQUAL TO
	{"gel", {'\u22db', 0}, 1}, // GREATER-THAN EQUAL TO OR LESS-THAN
	{"geq", {'\u2265', 0}, 1}, // GREATER-THAN OR EQUAL TO
	{"geqq", {'\u2267', 0}, 1}, // GREATER-THAN OVER EQUAL TO
	{"geqslant", {'\u2a7e', 0}, 1}, // GREATER-THAN OR SLANTED EQUAL TO
	{"ges", {'\u2a7e', 0}, 1}, // GREATER-THAN OR SLANTED EQUAL TO
	{"gescc", {'\u2aa9', 0}, 1}, // GREATER-THAN CLOSED BY CURVE ABOVE SLANTED EQUAL
	{"gesdot", {'\u2a80', 0}, 1}, // GREATER-THAN OR SLANTED EQUAL TO WITH DOT INSIDE
	{"gesdoto", {'\u2a82', 0}, 1}, // GREATER-THAN OR SLANTED EQUAL TO WITH DOT ABOVE
	{"gesdotol", {'\u2a84', 0}, 1}, // GREATER-THAN OR SLANTED EQUAL TO WITH DOT ABOVE LEFT
	{"gesl", {'\u22db', '\ufe00'}, 2}, // GREATER-THAN slanted EQUAL TO OR LESS-THAN
	{"gesles", {'\u2a94', 0}, 1}, // GREATER-THAN ABOVE SLANTED EQUAL ABOVE LESS-THAN ABOVE SLANTED EQUAL
	{"gfr", {'\U0001d524', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL G
	{"gg", {'\u226b', 0}, 1}, // MUCH GREATER-THAN
	{"ggg", {'\u22d9', 0}, 1}, // VERY MUCH GREATER-THAN
	{"ggr", {'\u03b3', 0}, 1}, // GREEK SMALL LETTER GAMMA
	{"gimel", {'\u2137', 0}, 1}, // GIMEL SYMBOL
	{"gjcy", {'\u0453', 0}, 1}, // CYRILLIC SMALL LETTER GJE
	{"gl", {'\u2277', 0}, 1}, // GREATER-THAN OR LESS-THAN
	{"glE", {'\u2a92', 0}, 1}, // GREATER-THAN ABOVE LESS-THAN ABOVE DOUBLE-LINE EQUAL
	{"gla", {'\u2aa5', 0}, 1}, // GREATER-THAN BESIDE LESS-THAN
	{"glj", {'\u2aa4', 0}, 1}, // GREATER-THAN OVERLAPPING LESS-THAN
	{"gnE", {'\u2269', 0}, 1}, // GREATER-THAN BUT NOT EQUAL TO
	{"gnap", {'\u2a8a', 0}, 1}, // GREATER-THAN AND NOT APPROXIMATE
	{"gnapprox", {'\u2a8a', 0}, 1}, // GREATER-THAN AND NOT APPROXIMATE
	{"gne", {'\u2a88', 0}, 1}, // GREATER-THAN AND SINGLE-LINE NOT EQUAL TO
	{"gneq", {'\u2a88', 0}, 1}, // GREATER-THAN AND SINGLE-LINE NOT EQUAL TO
	{"gneqq", {'\u2269', 0}, 1}, // GREATER-THAN BUT NOT EQUAL TO
	{"gnsim", {'\u22e7', 0}, 1}, // GREATER-THAN BUT NOT EQUIVALENT TO
	{"gopf", {'\U0001d558', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL G
	{"grave", {'`', 0}, 1}, // GRAVE ACCENT
	{"gscr", {'\u210a', 0}, 1}, // SCRIPT SMALL G
	{"gsdot", {'\u22d7', 0}, 1}, // GREATER-THAN WITH DOT
	{"gsim", {'\u2273', 0}, 1}, // GREATER-THAN OR EQUIVALENT TO
	{"gsime", {'\u2a8e', 0}, 1}, // GREATER-THAN ABOVE SIMILAR OR EQUAL
	{"gsiml", {'\u2a90', 0}, 1}, // GREATER-THAN ABOVE SIMILAR ABOVE LESS-THAN
	{"gt", {'>', 0}, 1}, // GREATER-THAN SIGN
	{"gtcc", {'\u2aa7', 0}, 1}, // GREATER-THAN CLOSED BY CURVE
	{"gtcir", {'\u2a7a', 0}, 1}, // GREATER-THAN WITH CIRCLE INSIDE
	{"gtdot", {'\u22d7', 0}, 1}, // GREATER-THAN WITH DOT
	{"gtlPar", {'\u2995', 0}, 1}, // DOUBLE LEFT ARC GREATER-THAN BRACKET
	{"gtquest", {'\u2a7c', 0}, 1}, // GREATER-THAN WITH QUESTION MARK ABOVE
	{"gtrapprox", {'\u2a86', 0}, 1}, // GREATER-THAN OR APPROXIMATE
	{"gtrarr", {'\u2978', 0}, 1}, // GREATER-THAN ABOVE RIGHTWARDS ARROW
	{"gtrdot", {'\u22d7', 0}, 1}, // GREATER-THAN WITH DOT
	{"gtreqless", {'\u22db', 0}, 1}, // GREATER-THAN EQUAL TO OR LESS-THAN
	{"gtreqqless", {'\u2a8c', 0}, 1}, // GREATER-THAN ABOVE DOUBLE-LINE EQUAL ABOVE LESS-THAN
	{"gtrless", {'\u2277', 0}, 1}, // GREATER-THAN OR LESS-THAN
	{"gtrpar", {'\u29a0', 0}, 1}, // SPHERICAL ANGLE OPENING LEFT
	{"gtrsim", {'\u2273', 0}, 1}, // GREATER-THAN OR EQUIVALENT TO
	{"gvertneqq", {'\u2269', '\ufe00'}, 2}, // GREATER-THAN BUT NOT EQUAL TO - with vertical stroke
	{"gvnE", {'\u2269', '\ufe00'}, 2}, // GREATER-THAN BUT NOT EQUAL TO - with vertical stroke
	{"hArr", {'\u21d4', 0}, 1}, // LEFT RIGHT DOUBLE ARROW
	{"hairsp", {'\u200a', 0}, 1}, // HAIR SPACE
	{"half", {'½', 0}, 1}, // VULGAR FRACTION ONE HALF
	{"hamilt", {'\u210b', 0}, 1}, // SCRIPT CAPITAL H
	{"hardcy", {'\u044a', 0}, 1}, // CYRILLIC SMALL LETTER HARD SIGN
	{"harr", {'\u2194', 0}, 1}, // LEFT RIGHT ARROW
	{"harrcir", {'\u2948', 0}, 1}, // LEFT RIGHT ARROW THROUGH SMALL CIRCLE
	{"harrw", {'\u21ad', 0}, 1}, // LEFT RIGHT WAVE ARROW
	{"hbar", {'\u210f', 0}, 1}, // PLANCK CONSTANT OVER TWO PI
	{"hcirc", {'\u0125', 0}, 1}, // LATIN SMALL LETTER H WITH CIRCUMFLEX
	{"hearts", {'\u2665', 0}, 1}, // BLACK HEART SUIT
	{"heartsuit", {'\u2665', 0}, 1}, // BLACK HEART SUIT
	{"hellip", {'\u2026', 0}, 1}, // HORIZONTAL ELLIPSIS
	{"hercon", {'\u22b9', 0}, 1}, // HERMITIAN CONJUGATE MATRIX
	{"hfr", {'\U0001d525', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL H
	{"hksearow", {'\u2925', 0}, 1}, // SOUTH EAST ARROW WITH HOOK
	{"hkswarow", {'\u2926', 0}, 1}, // SOUTH WEST ARROW WITH HOOK
	{"hoarr", {'\u21ff', 0}, 1}, // LEFT RIGHT OPEN-HEADED ARROW
	{"homtht", {'\u223b', 0}, 1}, // HOMOTHETIC
	{"hookleftarrow", {'\u21a9', 0}, 1}, // LEFTWARDS ARROW WITH HOOK
	{"hookrightarrow", {'\u21aa', 0}, 1}, // RIGHTWARDS ARROW WITH HOOK
	{"hopf", {'\U0001d559', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL H
	{"horbar", {'\u2015', 0}, 1}, // HORIZONTAL BAR
	{"hrglass", {'\u29d6', 0}, 1}, // WHITE HOURGLASS
	{"hscr", {'\U0001d4bd', 0}, 1}, // MATHEMATICAL SCRIPT SMALL H
	{"hslash", {'\u210f', 0}, 1}, // PLANCK CONSTANT OVER TWO PI
	{"hstrok", {'\u0127', 0}, 1}, // LATIN SMALL LETTER H WITH STROKE
	{"htimes", {'\u2a2f', 0}, 1}, // VECTOR OR CROSS PRODUCT
	{"hybull", {'\u2043', 0}, 1}, // HYPHEN BULLET
	{"hyphen", {'\u2010', 0}, 1}, // HYPHEN
	{"iacgr", {'\u03af', 0}, 1}, // GREEK SMALL LETTER IOTA WITH TONOS
	{"iacute", {'í', 0}, 1}, // LATIN SMALL LETTER I WITH ACUTE
	{"ic", {'\u2063', 0}, 1}, // INVISIBLE SEPARATOR
	{"icirc", {'î', 0}, 1}, // LATIN SMALL LETTER I WITH CIRCUMFLEX
	{"icy", {'\u0438', 0}, 1}, // CYRILLIC SMALL LETTER I
	{"idiagr", {'\u0390', 0}, 1}, // GREEK SMALL LETTER IOTA WITH DIALYTIKA AND TONOS
	{"idigr", {'\u03ca', 0}, 1}, // GREEK SMALL LETTER IOTA WITH DIALYTIKA
	{"iecy", {'\u0435', 0}, 1}, // CYRILLIC SMALL LETTER IE
	{"iexcl", {'¡', 0}, 1}, // INVERTED EXCLAMATION MARK
	{"iff", {'\u21d4', 0}, 1}, // LEFT RIGHT DOUBLE ARROW
	{"ifr", {'\U0001d526', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL I
	{"igr", {'\u03b9', 0}, 1}, // GREEK SMALL LETTER IOTA
	{"igrave", {'ì', 0}, 1}, // LATIN SMALL LETTER I WITH GRAVE
	{"ii", {'\u2148', 0}, 1}, // DOUBLE-STRUCK ITALIC SMALL I
	{"iiiint", {'\u2a0c', 0}, 1}, // QUADRUPLE INTEGRAL OPERATOR
	{"iiint", {'\u222d', 0}, 1}, // TRIPLE INTEGRAL
	{"iinfin", {'\u29dc', 0}, 1}, // INCOMPLETE INFINITY
	{"iiota", {'\u2129', 0}, 1}, // TURNED GREEK SMALL LETTER IOTA
	{"ijlig", {'\u0133', 0}, 1}, // LATIN SMALL LIGATURE IJ
	{"imacr", {'\u012b', 0}, 1}, // LATIN SMALL LETTER I WITH MACRON
	{"image", {'\u2111', 0}, 1}, // BLACK-LETTER CAPITAL I
	{"imagline", {'\u2110', 0}, 1}, // SCRIPT CAPITAL I
	{"imagpart", {'\u2111', 0}, 1}, // BLACK-LETTER CAPITAL I
	{"imath", {'\u0131', 0}, 1}, // LATIN SMALL LETTER DOTLESS I
	{"imof", {'\u22b7', 0}, 1}, // IMAGE OF
	{"imped", {'\u01b5', 0}, 1}, // LATIN CAPITAL LETTER Z WITH STROKE
	{"in", {'\u2208', 0}, 1}, // ELEMENT OF
	{"incare", {'\u2105', 0}, 1}, // CARE OF
	{"infin", {'\u221e', 0}, 1}, // INFINITY
	{"infintie", {'\u29dd', 0}, 1}, // TIE OVER INFINITY
	{"inodot", {'\u0131', 0}, 1}, // LATIN SMALL LETTER DOTLESS I
	{"int", {'\u222b', 0}, 1}, // INTEGRAL
	{"intcal", {'\u22ba', 0}, 1}, // INTERCALATE
	{"integers", {'\u2124', 0}, 1}, // DOUBLE-STRUCK CAPITAL Z
	{"intercal", {'\u22ba', 0}, 1}, // INTERCALATE
	{"intlarhk", {'\u2a17', 0}, 1}, // INTEGRAL WITH LEFTWARDS ARROW WITH HOOK
	{"intprod", {'\u2a3c', 0}, 1}, // INTERIOR PRODUCT
	{"iocy", {'\u0451', 0}, 1}, // CYRILLIC SMALL LETTER IO
	{"iogon", {'\u012f', 0}, 1}, // LATIN SMALL LETTER I WITH OGONEK
	{"iopf", {'\U0001d55a', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL I
	{"iota", {'\u03b9', 0}, 1}, // GREEK SMALL LETTER IOTA
	{"iprod", {'\u2a3c', 0}, 1}, // INTERIOR PRODUCT
	{"iprodr", {'\u2a3d', 0}, 1}, // RIGHTHAND INTERIOR PRODUCT
	{"iquest", {'¿', 0}, 1}, // INVERTED QUESTION MARK
	{"iscr", {'\U0001d4be', 0}, 1}, // MATHEMATICAL SCRIPT SMALL I
	{"isin", {'\u2208', 0}, 1}, // ELEMENT OF
	{"isinE", {'\u22f9', 0}, 1}, // ELEMENT OF WITH TWO HORIZONTAL STROKES
	{"isindot", {'\u22f5', 0}, 1}, // ELEMENT OF WITH DOT ABOVE
	{"isins", {'\u22f4', 0}, 1}, // SMALL ELEMENT OF WITH VERTICAL BAR AT END OF HORIZONTAL STROKE
	{"isinsv", {'\u22f3', 0}, 1}, // ELEMENT OF WITH VERTICAL BAR AT END OF HORIZONTAL STROKE
	{"isinv", {'\u2208', 0}, 1}, // ELEMENT OF
	{"isinvb", {'\u22f8', 0}, 1}, // ELEMENT OF WITH UNDERBAR
	{"it", {'\u2062', 0}, 1}, // INVISIBLE TIMES
	{"itilde", {'\u0129', 0}, 1}, // LATIN SMALL LETTER I WITH TILDE
	{"iukcy", {'\u0456', 0}, 1}, // CYRILLIC SMALL LETTER BYELORUSSIAN-UKRAINIAN I
	{"iuml", {'ï', 0}, 1}, // LATIN SMALL LETTER I WITH DIAERESIS
	{"jcirc", {'\u0135', 0}, 1}, // LATIN SMALL LETTER J WITH CIRCUMFLEX
	{"jcy", {'\u0439', 0}, 1}, // CYRILLIC SMALL LETTER SHORT I
	{"jfr", {'\U0001d527', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL J
	{"jmath", {'\u0237', 0}, 1}, // LATIN SMALL LETTER DOTLESS J
	{"jnodot", {'\u0237', 0}, 1}, // LATIN SMALL LETTER DOTLESS J
	{"jopf", {'\U0001d55b', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL J
	{"jscr", {'\U0001d4bf', 0}, 1}, // MATHEMATICAL SCRIPT SMALL J
	{"jsercy", {'\u0458', 0}, 1}, // CYRILLIC SMALL LETTER JE
	{"jukcy", {'\u0454', 0}, 1}, // CYRILLIC SMALL LETTER UKRAINIAN IE
	{"kappa", {'\u03ba', 0}, 1}, // GREEK SMALL LETTER KAPPA
	{"kappav", {'\u03f0', 0}, 1}, // GREEK KAPPA SYMBOL
	{"kcedil", {'\u0137', 0}, 1}, // LATIN SMALL LETTER K WITH CEDILLA
	{"kcy", {'\u043a', 0}, 1}, // CYRILLIC SMALL LETTER KA
	{"kfr", {'\U0001d528', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL K
	{"kgr", {'\u03ba', 0}, 1}, // GREEK SMALL LETTER KAPPA
	{"kgreen", {'\u0138', 0}, 1}, // LATIN SMALL LETTER KRA
	{"khcy", {'\u0445', 0}, 1}, // CYRILLIC SMALL LETTER HA
	{"khgr", {'\u03c7', 0}, 1}, // GREEK SMALL LETTER CHI
	{"kjcy", {'\u045c', 0}, 1}, // CYRILLIC SMALL LETTER KJE
	{"kopf", {'\U0001d55c', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL K
	{"koppa", {'\u03de', 0}, 1}, // GREEK LETTER KOPPA
	{"kscr", {'\U0001d4c0', 0}, 1}, // MATHEMATICAL SCRIPT SMALL K
	{"lAarr", {'\u21da', 0}, 1}, // LEFTWARDS TRIPLE ARROW
	{"lArr", {'\u21d0', 0}, 1}, // LEFTWARDS DOUBLE ARROW
	{"lAtail", {'\u291b', 0}, 1}, // LEFTWARDS DOUBLE ARROW-TAIL
	{"lBarr", {'\u290e', 0}, 1}, // LEFTWARDS TRIPLE DASH ARROW
	{"lE", {'\u2266', 0}, 1}, // LESS-THAN OVER EQUAL TO
	{"lEg", {'\u2a8b', 0}, 1}, // LESS-THAN ABOVE DOUBLE-LINE EQUAL ABOVE GREATER-THAN
	{"lHar", {'\u2962', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UP ABOVE LEFTWARDS HARPOON WITH BARB DOWN
	{"lacute", {'\u013a', 0}, 1}, // LATIN SMALL LETTER L WITH ACUTE
	{"laemptyv", {'\u29b4', 0}, 1}, // EMPTY SET WITH LEFT ARROW ABOVE
	{"lagran", {'\u2112', 0}, 1}, // SCRIPT CAPITAL L
	{"lambda", {'\u03bb', 0}, 1}, // GREEK SMALL LETTER LAMDA
	{"lang", {'\u27e8', 0}, 1}, // MATHEMATICAL LEFT ANGLE BRACKET
	{"langd", {'\u2991', 0}, 1}, // LEFT ANGLE BRACKET WITH DOT
	{"langle", {'\u27e8', 0}, 1}, // MATHEMATICAL LEFT ANGLE BRACKET
	{"lap", {'\u2a85', 0}, 1}, // LESS-THAN OR APPROXIMATE
	{"laquo", {'«', 0}, 1}, // LEFT-POINTING DOUBLE ANGLE QUOTATION MARK
	{"larr", {'\u2190', 0}, 1}, // LEFTWARDS ARROW
	{"larr2", {'\u21c7', 0}, 1}, // LEFTWARDS PAIRED ARROWS
	{"larrb", {'\u21e4', 0}, 1}, // LEFTWARDS ARROW TO BAR
	{"larrbfs", {'\u291f', 0}, 1}, // LEFTWARDS ARROW FROM BAR TO BLACK DIAMOND
	{"larrfs", {'\u291d', 0}, 1}, // LEFTWARDS ARROW TO BLACK DIAMOND
	{"larrhk", {'\u21a9', 0}, 1}, // LEFTWARDS ARROW WITH HOOK
	{"larrlp", {'\u21ab', 0}, 1}, // LEFTWARDS ARROW WITH LOOP
	{"larrpl", {'\u2939', 0}, 1}, // LEFT-SIDE ARC ANTICLOCKWISE ARROW
	{"larrsim", {'\u2973', 0}, 1}, // LEFTWARDS ARROW ABOVE TILDE OPERATOR
	{"larrtl", {'\u21a2', 0}, 1}, // LEFTWARDS ARROW WITH TAIL
	{"lat", {'\u2aab', 0}, 1}, // LARGER THAN
	{"latail", {'\u2919', 0}, 1}, // LEFTWARDS ARROW-TAIL
	{"late", {'\u2aad', 0}, 1}, // LARGER THAN OR EQUAL TO
	{"lates", {'\u2aad', '\ufe00'}, 2}, // LARGER THAN OR slanted EQUAL
	{"lbarr", {'\u290c', 0}, 1}, // LEFTWARDS DOUBLE DASH ARROW
	{"lbbrk", {'\u2772', 0}, 1}, // LIGHT LEFT TORTOISE SHELL BRACKET ORNAMENT
	{"lbrace", {'{', 0}, 1}, // LEFT CURLY BRACKET
	{"lbrack", {'[', 0}, 1}, // LEFT SQUARE BRACKET
	{"lbrke", {'\u298b', 0}, 1}, // LEFT SQUARE BRACKET WITH UNDERBAR
	{"lbrksld", {'\u298f', 0}, 1}, // LEFT SQUARE BRACKET WITH TICK IN BOTTOM CORNER
	{"lbrkslu", {'\u298d', 0}, 1}, // LEFT SQUARE BRACKET WITH TICK IN TOP CORNER
	{"lcaron", {'\u013e', 0}, 1}, // LATIN SMALL LETTER L WITH CARON
	{"lcedil", {'\u013c', 0}, 1}, // LATIN SMALL LETTER L WITH CEDILLA
	{"lceil", {'\u2308', 0}, 1}, // LEFT CEILING
	{"lcub", {'{', 0}, 1}, // LEFT CURLY BRACKET
	{"lcy", {'\u043b', 0}, 1}, // CYRILLIC SMALL LETTER EL
	{"ldca", {'\u2936', 0}, 1}, // ARROW POINTING DOWNWARDS THEN CURVING LEFTWARDS
	{"ldharb", {'\u2956', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWN TO BAR
	{"ldot", {'\u22d6', 0}, 1}, // LESS-THAN WITH DOT
	{"ldquo", {'\u201c', 0}, 1}, // LEFT DOUBLE QUOTATION MARK
	{"ldquor", {'\u201e', 0}, 1}, // DOUBLE LOW-9 QUOTATION MARK
	{"ldrdhar", {'\u2967', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWN ABOVE RIGHTWARDS HARPOON WITH BARB DOWN
	{"ldrdshar", {'\u2950', 0}, 1}, // LEFT BARB DOWN RIGHT BARB DOWN HARPOON
	{"ldrushar", {'\u294b', 0}, 1}, // LEFT BARB DOWN RIGHT BARB UP HARPOON
	{"ldsh", {'\u21b2', 0}, 1}, // DOWNWARDS ARROW WITH TIP LEFTWARDS
	{"le", {'\u2264', 0}, 1}, // LESS-THAN OR EQUAL TO
	{"leftarrow", {'\u2190', 0}, 1}, // LEFTWARDS ARROW
	{"leftarrowtail", {'\u21a2', 0}, 1}, // LEFTWARDS ARROW WITH TAIL
	{"leftharpoondown", {'\u21bd', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWNWARDS
	{"leftharpoonup", {'\u21bc', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UPWARDS
	{"leftleftarrows", {'\u21c7', 0}, 1}, // LEFTWARDS PAIRED ARROWS
	{"leftrightarrow", {'\u2194', 0}, 1}, // LEFT RIGHT ARROW
	{"leftrightarrows", {'\u21c6', 0}, 1}, // LEFTWARDS ARROW OVER RIGHTWARDS ARROW
	{"leftrightharpoons", {'\u21cb', 0}, 1}, // LEFTWARDS HARPOON OVER RIGHTWARDS HARPOON
	{"leftrightsquigarrow", {'\u21ad', 0}, 1}, // LEFT RIGHT WAVE ARROW
	{"leftthreetimes", {'\u22cb', 0}, 1}, // LEFT SEMIDIRECT PRODUCT
	{"leg", {'\u22da', 0}, 1}, // LESS-THAN EQUAL TO OR GREATER-THAN
	{"leq", {'\u2264', 0}, 1}, // LESS-THAN OR EQUAL TO
	{"leqq", {'\u2266', 0}, 1}, // LESS-THAN OVER EQUAL TO
	{"leqslant", {'\u2a7d', 0}, 1}, // LESS-THAN OR SLANTED EQUAL TO
	{"les", {'\u2a7d', 0}, 1}, // LESS-THAN OR SLANTED EQUAL TO
	{"lescc", {'\u2aa8', 0}, 1}, // LESS-THAN CLOSED BY CURVE ABOVE SLANTED EQUAL
	{"lesdot", {'\u2a7f', 0}, 1}, // LESS-THAN OR SLANTED EQUAL TO WITH DOT INSIDE
	{"lesdoto", {'\u2a81', 0}, 1}, // LESS-THAN OR SLANTED EQUAL TO WITH DOT ABOVE
	{"lesdotor", {'\u2a83', 0}, 1}, // LESS-THAN OR SLANTED EQUAL TO WITH DOT ABOVE RIGHT
	{"lesg", {'\u22da', '\ufe00'}, 2}, // LESS-THAN slanted EQUAL TO OR GREATER-THAN
	{"lesges", {'\u2a93', 0}, 1}, // LESS-THAN ABOVE SLANTED EQUAL ABOVE GREATER-THAN ABOVE SLANTED EQUAL
	{"lessapprox", {'\u2a85', 0}, 1}, // LESS-THAN OR APPROXIMATE
	{"lessdot", {'\u22d6', 0}, 1}, // LESS-THAN WITH DOT
	{"lesseqgtr", {'\u22da', 0}, 1}, // LESS-THAN EQUAL TO OR GREATER-THAN
	{"lesseqqgtr", {'\u2a8b', 0}, 1}, // LESS-THAN ABOVE DOUBLE-LINE EQUAL ABOVE GREATER-THAN
	{"lessgtr", {'\u2276', 0}, 1}, // LESS-THAN OR GREATER-THAN
	{"lesssim", {'\u2272', 0}, 1}, // LESS-THAN OR EQUIVALENT TO
	{"lfbowtie", {'\u29d1', 0}, 1}, // BOWTIE WITH LEFT HALF BLACK
	{"lfisht", {'\u297c', 0}, 1}, // LEFT FISH TAIL
	{"lfloor", {'\u230a', 0}, 1}, // LEFT FLOOR
	{"lfr", {'\U0001d529', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL L
	{"lftimes", {'\u29d4', 0}, 1}, // TIMES WITH LEFT HALF BLACK
	{"lg", {'\u2276', 0}, 1}, // LESS-THAN OR GREATER-THAN
	{"lgE", {'\u2a91', 0}, 1}, // LESS-THAN ABOVE GREATER-THAN ABOVE DOUBLE-LINE EQUAL
	{"lgr", {'\u03bb', 0}, 1}, // GREEK SMALL LETTER LAMDA
	{"lhard", {'\u21bd', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWNWARDS
	{"lharu", {'\u21bc', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UPWARDS
	{"lharul", {'\u296a', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UP ABOVE LONG DASH
	{"lhblk", {'\u2584', 0}, 1}, // LOWER HALF BLOCK
	{"ljcy", {'\u0459', 0}, 1}, // CYRILLIC SMALL LETTER LJE
	{"ll", {'\u226a', 0}, 1}, // MUCH LESS-THAN
	{"llarr", {'\u21c7', 0}, 1}, // LEFTWARDS PAIRED ARROWS
	{"llcorner", {'\u231e', 0}, 1}, // BOTTOM LEFT CORNER
	{"llhard", {'\u296b', 0}, 1}, // LEFTWARDS HARPOON WITH BARB DOWN BELOW LONG DASH
	{"lltri", {'\u25fa', 0}, 1}, // LOWER LEFT TRIANGLE
	{"lltrif", {'\u25e3', 0}, 1}, // BLACK LOWER LEFT TRIANGLE
	{"lmidot", {'\u0140', 0}, 1}, // LATIN SMALL LETTER L WITH MIDDLE DOT
	{"lmoust", {'\u23b0', 0}, 1}, // UPPER LEFT OR LOWER RIGHT CURLY BRACKET SECTION
	{"lmoustache", {'\u23b0', 0}, 1}, // UPPER LEFT OR LOWER RIGHT CURLY BRACKET SECTION
	{"lnE", {'\u2268', 0}, 1}, // LESS-THAN BUT NOT EQUAL TO
	{"lnap", {'\u2a89', 0}, 1}, // LESS-THAN AND NOT APPROXIMATE
	{"lnapprox", {'\u2a89', 0}, 1}, // LESS-THAN AND NOT APPROXIMATE
	{"lne", {'\u2a87', 0}, 1}, // LESS-THAN AND SINGLE-LINE NOT EQUAL TO
	{"lneq", {'\u2a87', 0}, 1}, // LESS-THAN AND SINGLE-LINE NOT EQUAL TO
	{"lneqq", {'\u2268', 0}, 1}, // LESS-THAN BUT NOT EQUAL TO
	{"lnsim", {'\u22e6', 0}, 1}, // LESS-THAN BUT NOT EQUIVALENT TO
	{"loang", {'\u27ec', 0}, 1}, // MATHEMATICAL LEFT WHITE TORTOISE SHELL BRACKET
	{"loarr", {'\u21fd', 0}, 1}, // LEFTWARDS OPEN-HEADED ARROW
	{"lobrk", {'\u27e6', 0}, 1}, // MATHEMATICAL LEFT WHITE SQUARE BRACKET
	{"locub", {'\u2983', 0}, 1}, // LEFT WHITE CURLY BRACKET
	{"longleftarrow", {'\u27f5', 0}, 1}, // LONG LEFTWARDS ARROW
	{"longleftrightarrow", {'\u27f7', 0}, 1}, // LONG LEFT RIGHT ARROW
	{"longmapsto", {'\u27fc', 0}, 1}, // LONG RIGHTWARDS ARROW FROM BAR
	{"longrightarrow", {'\u27f6', 0}, 1}, // LONG RIGHTWARDS ARROW
	{"looparrowleft", {'\u21ab', 0}, 1}, // LEFTWARDS ARROW WITH LOOP
	{"looparrowright", {'\u21ac', 0}, 1}, // RIGHTWARDS ARROW WITH LOOP
	{"lopar", {'\u2985', 0}, 1}, // LEFT WHITE PARENTHESIS
	{"lopf", {'\U0001d55d', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL L
	{"loplus", {'\u2a2d', 0}, 1}, // PLUS SIGN IN LEFT HALF CIRCLE
	{"lotimes", {'\u2a34', 0}, 1}, // MULTIPLICATION SIGN IN LEFT HALF CIRCLE
	{"lowast", {'\u2217', 0}, 1}, // ASTERISK OPERATOR
	{"lowbar", {'_', 0}, 1}, // LOW LINE
	{"lowint", {'\u2a1c', 0}, 1}, // INTEGRAL WITH UNDERBAR
	{"loz", {'\u25ca', 0}, 1}, // LOZENGE
	{"lozenge", {'\u25ca', 0}, 1}, // LOZENGE
	{"lozf", {'\u29eb', 0}, 1}, // BLACK LOZENGE
	{"lpar", {'(', 0}, 1}, // LEFT PARENTHESIS
	{"lpargt", {'\u29a0', 0}, 1}, // SPHERICAL ANGLE OPENING LEFT
	{"lparlt", {'\u2993', 0}, 1}, // LEFT ARC LESS-THAN BRACKET
	{"lrarr", {'\u21c6', 0}, 1}, // LEFTWARDS ARROW OVER RIGHTWARDS ARROW
	{"lrarr2", {'\u21c6', 0}, 1}, // LEFTWARDS ARROW OVER RIGHTWARDS ARROW
	{"lrcorner", {'\u231f', 0}, 1}, // BOTTOM RIGHT CORNER
	{"lrhar", {'\u21cb', 0}, 1}, // LEFTWARDS HARPOON OVER RIGHTWARDS HARPOON
	{"lrhar2", {'\u21cb', 0}, 1}, // LEFTWARDS HARPOON OVER RIGHTWARDS HARPOON
	{"lrhard", {'\u296d', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWN BELOW LONG DASH
	{"lrm", {'\u200e', 0}, 1}, // LEFT-TO-RIGHT MARK
	{"lrtri", {'\u22bf', 0}, 1}, // RIGHT TRIANGLE
	{"lsaquo", {'\u2039', 0}, 1}, // SINGLE LEFT-POINTING ANGLE QUOTATION MARK
	{"lscr", {'\U0001d4c1', 0}, 1}, // MATHEMATICAL SCRIPT SMALL L
	{"lsh", {'\u21b0', 0}, 1}, // UPWARDS ARROW WITH TIP LEFTWARDS
	{"lsim", {'\u2272', 0}, 1}, // LESS-THAN OR EQUIVALENT TO
	{"lsime", {'\u2a8d', 0}, 1}, // LESS-THAN ABOVE SIMILAR OR EQUAL
	{"lsimg", {'\u2a8f', 0}, 1}, // LESS-THAN ABOVE SIMILAR ABOVE GREATER-THAN
	{"lsqb", {'[', 0}, 1}, // LEFT SQUARE BRACKET
	{"lsquo", {'\u2018', 0}, 1}, // LEFT SINGLE QUOTATION MARK
	{"lsquor", {'\u201a', 0}, 1}, // SINGLE LOW-9 QUOTATION MARK
	{"lstrok", {'\u0142', 0}, 1}, // LATIN SMALL LETTER L WITH STROKE
	{"lt", {'<', 0}, 1}, // LESS-THAN SIGN
	{"ltcc", {'\u2aa6', 0}, 1}, // LESS-THAN CLOSED BY CURVE
	{"ltcir", {'\u2a79', 0}, 1}, // LESS-THAN WITH CIRCLE INSIDE
	{"ltdot", {'\u22d6', 0}, 1}, // LESS-THAN WITH DOT
	{"lthree", {'\u22cb', 0}, 1}, // LEFT SEMIDIRECT PRODUCT
	{"ltimes", {'\u22c9', 0}, 1}, // LEFT NORMAL FACTOR SEMIDIRECT PRODUCT
	{"ltlarr", {'\u2976', 0}, 1}, // LESS-THAN ABOVE LEFTWARDS ARROW
	{"ltquest", {'\u2a7b', 0}, 1}, // LESS-THAN WITH QUESTION MARK ABOVE
	{"ltrPar", {'\u2996', 0}, 1}, // DOUBLE RIGHT ARC LESS-THAN BRACKET
	{"ltri", {'\u25c3', 0}, 1}, // WHITE LEFT-POINTING SMALL TRIANGLE
	{"ltrie", {'\u22b4', 0}, 1}, // NORMAL SUBGROUP OF OR EQUAL TO
	{"ltrif", {'\u25c2', 0}, 1}, // BLACK LEFT-POINTING SMALL TRIANGLE
	{"ltrivb", {'\u29cf', 0}, 1}, // LEFT TRIANGLE BESIDE VERTICAL BAR
	{"luharb", {'\u2952', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UP TO BAR
	{"lurdshar", {'\u294a', 0}, 1}, // LEFT BARB UP RIGHT BARB DOWN HARPOON
	{"luruhar", {'\u2966', 0}, 1}, // LEFTWARDS HARPOON WITH BARB UP ABOVE RIGHTWARDS HARPOON WITH BARB UP
	{"lurushar", {'\u294e', 0}, 1}, // LEFT BARB UP RIGHT BARB UP HARPOON
	{"lvertneqq", {'\u2268', '\ufe00'}, 2}, // LESS-THAN BUT NOT EQUAL TO - with vertical stroke
	{"lvnE", {'\u2268', '\ufe00'}, 2}, // LESS-THAN BUT NOT EQUAL TO - with vertical stroke
	{"mDDot", {'\u223a', 0}, 1}, // GEOMETRIC PROPORTION
	{"macr", {'¯', 0}, 1}, // MACRON
	{"male", {'\u2642', 0}, 1}, // MALE SIGN
	{"malt", {'\u2720', 0}, 1}, // MALTESE CROSS
	{"maltese", {'\u2720', 0}, 1}, // MALTESE CROSS
	{"map", {'\u21a6', 0}, 1}, // RIGHTWARDS ARROW FROM BAR
	{"mapsto", {'\u21a6', 0}, 1}, // RIGHTWARDS ARROW FROM BAR
	{"mapstodown", {'\u21a7', 0}, 1}, // DOWNWARDS ARROW FROM BAR
	{"mapstoleft", {'\u21a4', 0}, 1}, // LEFTWARDS ARROW FROM BAR
	{"mapstoup", {'\u21a5', 0}, 1}, // UPWARDS ARROW FROM BAR
	{"marker", {'\u25ae', 0}, 1}, // BLACK VERTICAL RECTANGLE
	{"mcomma", {'\u2a29', 0}, 1}, // MINUS SIGN WITH COMMA ABOVE
	{"mcy", {'\u043c', 0}, 1}, // CYRILLIC SMALL LETTER EM
	{"mdash", {'\u2014', 0}, 1}, // EM DASH
	{"measuredangle", {'\u2221', 0}, 1}, // MEASURED ANGLE
	{"mfr", {'\U0001d52a', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL M
	{"mgr", {'\u03bc', 0}, 1}, // GREEK SMALL LETTER MU
	{"mho", {'\u2127', 0}, 1}, // INVERTED OHM SIGN
	{"micro", {'µ', 0}, 1}, // MICRO SIGN
	{"mid", {'\u2223', 0}, 1}, // DIVIDES
	{"midast", {'*', 0}, 1}, // ASTERISK
	{"midcir", {'\u2af0', 0}, 1}, // VERTICAL LINE WITH CIRCLE BELOW
	{"middot", {'·', 0}, 1}, // MIDDLE DOT
	{"minus", {'\u2212', 0}, 1}, // MINUS SIGN
	{"minusb", {'\u229f', 0}, 1}, // SQUARED MINUS
	{"minusd", {'\u2238', 0}, 1}, // DOT MINUS
	{"minusdu", {'\u2a2a', 0}, 1}, // MINUS SIGN WITH DOT BELOW
	{"mlcp", {'\u2adb', 0}, 1}, // TRANSVERSAL INTERSECTION
	{"mldr", {'\u2026', 0}, 1}, // HORIZONTAL ELLIPSIS
	{"mnplus", {'\u2213', 0}, 1}, // MINUS-OR-PLUS SIGN
	{"models", {'\u22a7', 0}, 1}, // MODELS
	{"mopf", {'\U0001d55e', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL M
	{"mp", {'\u2213', 0}, 1}, // MINUS-OR-PLUS SIGN
	{"mscr", {'\U0001d4c2', 0}, 1}, // MATHEMATICAL SCRIPT SMALL M
	{"mstpos", {'\u223e', 0}, 1}, // INVERTED LAZY S
	{"mu", {'\u03bc', 0}, 1}, // GREEK SMALL LETTER MU
	{"multimap", {'\u22b8', 0}, 1}, // MULTIMAP
	{"mumap", {'\u22b8', 0}, 1}, // MULTIMAP
	{"nGg", {'\u22d9', '\u0338'}, 2}, // VERY MUCH GREATER-THAN with slash
	{"nGt", {'\u226b', '\u20d2'}, 2}, // MUCH GREATER THAN with vertical line
	{"nGtv", {'\u226b', '\u0338'}, 2}, // MUCH GREATER THAN with slash
	{"nLeftarrow", {'\u21cd', 0}, 1}, // LEFTWARDS DOUBLE ARROW WITH STROKE
	{"nLeftrightarrow", {'\u21ce', 0}, 1}, // LEFT RIGHT DOUBLE ARROW WITH STROKE
	{"nLl", {'\u22d8', '\u0338'}, 2}, // VERY MUCH LESS-THAN with slash
	{"nLt", {'\u226a', '\u20d2'}, 2}, // MUCH LESS THAN with vertical line
	{"nLtv", {'\u226a', '\u0338'}, 2}, // MUCH LESS THAN with slash
	{"nRightarrow", {'\u21cf', 0}, 1}, // RIGHTWARDS DOUBLE ARROW WITH STROKE
	{"nVDash", {'\u22af', 0}, 1}, // NEGATED DOUBLE VERTICAL BAR DOUBLE RIGHT TURNSTILE
	{"nVdash", {'\u22ae', 0}, 1}, // DOES NOT FORCE
	{"nabla", {'\u2207', 0}, 1}, // NABLA
	{"nacute", {'\u0144', 0}, 1}, // LATIN SMALL LETTER N WITH ACUTE
	{"nang", {'\u2220', '\u20d2'}, 2}, // ANGLE with vertical line
	{"nap", {'\u2249', 0}, 1}, // NOT ALMOST EQUAL TO
	{"napE", {'\u2a70', '\u0338'}, 2}, // APPROXIMATELY EQUAL OR EQUAL TO with slash
	{"napid", {'\u224b', '\u0338'}, 2}, // TRIPLE TILDE with slash
	{"napos", {'\u0149', 0}, 1}, // LATIN SMALL LETTER N PRECEDED BY APOSTROPHE
	{"napprox", {'\u2249', 0}, 1}, // NOT ALMOST EQUAL TO
	{"natur", {'\u266e', 0}, 1}, // MUSIC NATURAL SIGN
	{"natural", {'\u266e', 0}, 1}, // MUSIC NATURAL SIGN
	{"naturals", {'\u2115', 0}, 1}, // DOUBLE-STRUCK CAPITAL N
	{"nbsp", {'\u00a0', 0}, 1}, // NO-BREAK SPACE
	{"nbump", {'\u224e', '\u0338'}, 2}, // GEOMETRICALLY EQUIVALENT TO with slash
	{"nbumpe", {'\u224f', '\u0338'}, 2}, // DIFFERENCE BETWEEN with slash
	{"ncap", {'\u2a43', 0}, 1}, // INTERSECTION WITH OVERBAR
	{"ncaron", {'\u0148', 0}, 1}, // LATIN SMALL LETTER N WITH CARON
	{"ncedil", {'\u0146', 0}, 1}, // LATIN SMALL LETTER N WITH CEDILLA
	{"ncong", {'\u2247', 0}, 1}, // NEITHER APPROXIMATELY NOR ACTUALLY EQUAL TO
	{"ncongdot", {'\u2a6d', '\u0338'}, 2}, // CONGRUENT WITH DOT ABOVE with slash
	{"ncup", {'\u2a42', 0}, 1}, // UNION WITH OVERBAR
	{"ncy", {'\u043d', 0}, 1}, // CYRILLIC SMALL LETTER EN
	{"ndash", {'\u2013', 0}, 1}, // EN DASH
	{"ne", {'\u2260', 0}, 1}, // NOT EQUAL TO
	{"neArr", {'\u21d7', 0}, 1}, // NORTH EAST DOUBLE ARROW
	{"nearhk", {'\u2924', 0}, 1}, // NORTH EAST ARROW WITH HOOK
	{"nearr", {'\u2197', 0}, 1}, // NORTH EAST ARROW
	{"nearrow", {'\u2197', 0}, 1}, // NORTH EAST ARROW
	{"nedot", {'\u2250', '\u0338'}, 2}, // APPROACHES THE LIMIT with slash
	{"neonwarr", {'\u2931', 0}, 1}, // NORTH EAST ARROW CROSSING NORTH WEST ARROW
	{"neosearr", {'\u292e', 0}, 1}, // NORTH EAST ARROW CROSSING SOUTH EAST ARROW
	{"nequiv", {'\u2262', 0}, 1}, // NOT IDENTICAL TO
	{"nesear", {'\u2928', 0}, 1}, // NORTH EAST ARROW AND SOUTH EAST ARROW
	{"nesim", {'\u2242', '\u0338'}, 2}, // MINUS TILDE with slash
	{"neswsarr", {'\u2922', 0}, 1}, // NORTH EAST AND SOUTH WEST ARROW
	{"nexist", {'\u2204', 0}, 1}, // THERE DOES NOT EXIST
	{"nexists", {'\u2204', 0}, 1}, // THERE DOES NOT EXIST
	{"nfr", {'\U0001d52b', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL N
	{"ngE", {'\u2267', '\u0338'}, 2}, // GREATER-THAN OVER EQUAL TO with slash
	{"nge", {'\u2271', 0}, 1}, // NEITHER GREATER-THAN NOR EQUAL TO
	{"ngeq", {'\u2271', 0}, 1}, // NEITHER GREATER-THAN NOR EQUAL TO
	{"ngeqq", {'\u2267', '\u0338'}, 2}, // GREATER-THAN OVER EQUAL TO with slash
	{"ngeqslant", {'\u2a7e', '\u0338'}, 2}, // GREATER-THAN OR SLANTED EQUAL TO with slash
	{"nges", {'\u2a7e', '\u0338'}, 2}, // GREATER-THAN OR SLANTED EQUAL TO with slash
	{"ngr", {'\u03bd', 0}, 1}, // GREEK SMALL LETTER NU
	{"ngsim", {'\u2275', 0}, 1}, // NEITHER GREATER-THAN NOR EQUIVALENT TO
	{"ngt", {'\u226f', 0}, 1}, // NOT GREATER-THAN
	{"ngtr", {'\u226f', 0}, 1}, // NOT GREATER-THAN
	{"nhArr", {'\u21ce', 0}, 1}, // LEFT RIGHT DOUBLE ARROW WITH STROKE
	{"nharr", {'\u21ae', 0}, 1}, // LEFT RIGHT ARROW WITH STROKE
	{"nhpar", {'\u2af2', 0}, 1}, // PARALLEL WITH HORIZONTAL STROKE
	{"ni", {'\u220b', 0}, 1}, // CONTAINS AS MEMBER
	{"nis", {'\u22fc', 0}, 1}, // SMALL CONTAINS WITH VERTICAL BAR AT END OF HORIZONTAL STROKE
	{"nisd", {'\u22fa', 0}, 1}, // CONTAINS WITH LONG HORIZONTAL STROKE
	{"niv", {'\u220b', 0}, 1}, // CONTAINS AS MEMBER
	{"njcy", {'\u045a', 0}, 1}, // CYRILLIC SMALL LETTER NJE
	{"nlArr", {'\u21cd', 0}, 1}, // LEFTWARDS DOUBLE ARROW WITH STROKE
	{"nlE", {'\u2266', '\u0338'}, 2}, // LESS-THAN OVER EQUAL TO with slash
	{"nlarr", {'\u219a', 0}, 1}, // LEFTWARDS ARROW WITH STROKE
	{"nldr", {'\u2025', 0}, 1}, // TWO DOT LEADER
	{"nle", {'\u2270', 0}, 1}, // NEITHER LESS-THAN NOR EQUAL TO
	{"nleftarrow", {'\u219a', 0}, 1}, // LEFTWARDS ARROW WITH STROKE
	{"nleftrightarrow", {'\u21ae', 0}, 1}, // LEFT RIGHT ARROW WITH STROKE
	{"nleq", {'\u2270', 0}, 1}, // NEITHER LESS-THAN NOR EQUAL TO
	{"nleqq", {'\u2266', '\u0338'}, 2}, // LESS-THAN OVER EQUAL TO with slash
	{"nleqslant", {'\u2a7d', '\u0338'}, 2}, // LESS-THAN OR SLANTED EQUAL TO with slash
	{"nles", {'\u2a7d', '\u0338'}, 2}, // LESS-THAN OR SLANTED EQUAL TO with slash
	{"nless", {'\u226e', 0}, 1}, // NOT LESS-THAN
	{"nlsim", {'\u2274', 0}, 1}, // NEITHER LESS-THAN NOR EQUIVALENT TO
	{"nlt", {'\u226e', 0}, 1}, // NOT LESS-THAN
	{"nltri", {'\u22ea', 0}, 1}, // NOT NORMAL SUBGROUP OF
	{"nltrie", {'\u22ec', 0}, 1}, // NOT NORMAL SUBGROUP OF OR EQUAL TO
	{"nltrivb", {'\u29cf', '\u0338'}, 2}, // LEFT TRIANGLE BESIDE VERTICAL BAR with slash
	{"nmid", {'\u2224', 0}, 1}, // DOES NOT DIVIDE
	{"nopf", {'\U0001d55f', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL N
	{"not", {'¬', 0}, 1}, // NOT SIGN
	{"notin", {'\u2209', 0}, 1}, // NOT AN ELEMENT OF
	{"notinE", {'\u22f9', '\u0338'}, 2}, // ELEMENT OF WITH TWO HORIZONTAL STROKES with slash
	{"notindot", {'\u22f5', '\u0338'}, 2}, // ELEMENT OF WITH DOT ABOVE with slash
	{"notinva", {'\u2209', 0}, 1}, // NOT AN ELEMENT OF
	{"notinvb", {'\u22f7', 0}, 1}, // SMALL ELEMENT OF WITH OVERBAR
	{"notinvc", {'\u22f6', 0}, 1}, // ELEMENT OF WITH OVERBAR
	{"notni", {'\u220c', 0}, 1}, // DOES NOT CONTAIN AS MEMBER
	{"notniva", {'\u220c', 0}, 1}, // DOES NOT CONTAIN AS MEMBER
	{"notnivb", {'\u22fe', 0}, 1}, // SMALL CONTAINS WITH OVERBAR
	{"notnivc", {'\u22fd', 0}, 1}, // CONTAINS WITH OVERBAR
	{"npar", {'\u2226', 0}, 1}, // NOT PARALLEL TO
	{"nparallel", {'\u2226', 0}, 1}, // NOT PARALLEL TO
	{"nparsl", {'\u2afd', '\u20e5'}, 2}, // DOUBLE SOLIDUS OPERATOR with reverse slash
	{"npart", {'\u2202', '\u0338'}, 2}, // PARTIAL DIFFERENTIAL with slash
	{"npolint", {'\u2a14', 0}, 1}, // LINE INTEGRATION NOT INCLUDING THE POLE
	{"npr", {'\u2280', 0}, 1}, // DOES NOT PRECEDE
	{"nprcue", {'\u22e0', 0}, 1}, // DOES NOT PRECEDE OR EQUAL
	{"npre", {'\u2aaf', '\u0338'}, 2}, // PRECEDES ABOVE SINGLE-LINE EQUALS SIGN with slash
	{"nprec", {'\u2280', 0}, 1}, // DOES NOT PRECEDE
	{"npreceq", {'\u2aaf', '\u0338'}, 2}, // PRECEDES ABOVE SINGLE-LINE EQUALS SIGN with slash
	{"nprsim", {'\u227e', '\u0338'}, 2}, // PRECEDES OR EQUIVALENT TO with slash
	{"nrArr", {'\u21cf', 0}, 1}, // RIGHTWARDS DOUBLE ARROW WITH STROKE
	{"nrarr", {'\u219b', 0}, 1}, // RIGHTWARDS ARROW WITH STROKE
	{"nrarrc", {'\u2933', '\u0338'}, 2}, // WAVE ARROW POINTING DIRECTLY RIGHT with slash
	{"nrarrw", {'\u219d', '\u0338'}, 2}, // RIGHTWARDS WAVE ARROW with slash
	{"nrightarrow", {'\u219b', 0}, 1}, // RIGHTWARDS ARROW WITH STROKE
	{"nrtri", {'\u22eb', 0}, 1}, // DOES NOT CONTAIN AS NORMAL SUBGROUP
	{"nrtrie", {'\u22ed', 0}, 1}, // DOES NOT CONTAIN AS NORMAL SUBGROUP OR EQUAL
	{"nsGt", {'\u2aa2', '\u0338'}, 2}, // DOUBLE NESTED GREATER-THAN with slash
	{"nsLt", {'\u2aa1', '\u0338'}, 2}, // DOUBLE NESTED LESS-THAN with slash
	{"nsc", {'\u2281', 0}, 1}, // DOES NOT SUCCEED
	{"nsccue", {'\u22e1', 0}, 1}, // DOES NOT SUCCEED OR EQUAL
	{"nsce", {'\u2ab0', '\u0338'}, 2}, // SUCCEEDS ABOVE SINGLE-LINE EQUALS SIGN with slash
	{"nscr", {'\U0001d4c3', 0}, 1}, // MATHEMATICAL SCRIPT SMALL N
	{"nscsim", {'\u227f', '\u0338'}, 2}, // SUCCEEDS OR EQUIVALENT TO with slash
	{"nshortmid", {'\u2224', 0}, 1}, // DOES NOT DIVIDE
	{"nshortparallel", {'\u2226', 0}, 1}, // NOT PARALLEL TO
	{"nsim", {'\u2241', 0}, 1}, // NOT TILDE
	{"nsime", {'\u2244', 0}, 1}, // NOT ASYMPTOTICALLY EQUAL TO
	{"nsimeq", {'\u2244', 0}, 1}, // NOT ASYMPTOTICALLY EQUAL TO
	{"nsmid", {'\u2224', 0}, 1}, // DOES NOT DIVIDE
	{"nspar", {'\u2226', 0}, 1}, // NOT PARALLEL TO
	{"nsqsub", {'\u228f', '\u0338'}, 2}, // SQUARE IMAGE OF with slash
	{"nsqsube", {'\u22e2', 0}, 1}, // NOT SQUARE IMAGE OF OR EQUAL TO
	{"nsqsup", {'\u2290', '\u0338'}, 2}, // SQUARE ORIGINAL OF with slash
	{"nsqsupe", {'\u22e3', 0}, 1}, // NOT SQUARE ORIGINAL OF OR EQUAL TO
	{"nsub", {'\u2284', 0}, 1}, // NOT A SUBSET OF
	{"nsubE", {'\u2ac5', '\u0338'}, 2}, // SUBSET OF ABOVE EQUALS SIGN with slash
	{"nsube", {'\u2288', 0}, 1}, // NEITHER A SUBSET OF NOR EQUAL TO
	{"nsubset", {'\u2282', '\u20d2'}, 2}, // SUBSET OF with vertical line
	{"nsubseteq", {'\u2288', 0}, 1}, // NEITHER A SUBSET OF NOR EQUAL TO
	{"nsubseteqq", {'\u2ac5', '\u0338'}, 2}, // SUBSET OF ABOVE EQUALS SIGN with slash
	{"nsucc", {'\u2281', 0}, 1}, // DOES NOT SUCCEED
	{"nsucceq", {'\u2ab0', '\u0338'}, 2}, // SUCCEEDS ABOVE SINGLE-LINE EQUALS SIGN with slash
	{"nsup", {'\u2285', 0}, 1}, // NOT A SUPERSET OF
	{"nsupE", {'\u2ac6', '\u0338'}, 2}, // SUPERSET OF ABOVE EQUALS SIGN with slash
	{"nsupe", {'\u2289', 0}, 1}, // NEITHER A SUPERSET OF NOR EQUAL TO
	{"nsupset", {'\u2283', '\u20d2'}, 2}, // SUPERSET OF with vertical line
	{"nsupseteq", {'\u2289', 0}, 1}, // NEITHER A SUPERSET OF NOR EQUAL TO
	{"nsupseteqq", {'\u2ac6', '\u0338'}, 2}, // SUPERSET OF ABOVE EQUALS SIGN with slash
	{"ntgl", {'\u2279', 0}, 1}, // NEITHER GREATER-THAN NOR LESS-THAN
	{"ntilde", {'ñ', 0}, 1}, // LATIN SMALL LETTER N WITH TILDE
	{"ntlg", {'\u2278', 0}, 1}, // NEITHER LESS-THAN NOR GREATER-THAN
	{"ntriangleleft", {'\u22ea', 0}, 1}, // NOT NORMAL SUBGROUP OF
	{"ntrianglelefteq", {'\u22ec', 0}, 1}, // NOT NORMAL SUBGROUP OF OR EQUAL TO
	{"ntriangleright", {'\u22eb', 0}, 1}, // DOES NOT CONTAIN AS NORMAL SUBGROUP
	{"ntrianglerighteq", {'\u22ed', 0}, 1}, // DOES NOT CONTAIN AS NORMAL SUBGROUP OR EQUAL
	{"nu", {'\u03bd', 0}, 1}, // GREEK SMALL LETTER NU
	{"num", {'#', 0}, 1}, // NUMBER SIGN
	{"numero", {'\u2116', 0}, 1}, // NUMERO SIGN
	{"numsp", {'\u2007', 0}, 1}, // FIGURE SPACE
	{"nvDash", {'\u22ad', 0}, 1}, // NOT TRUE
	{"nvHarr", {'\u2904', 0}, 1}, // LEFT RIGHT DOUBLE ARROW WITH VERTICAL STROKE
	{"nvap", {'\u224d', '\u20d2'}, 2}, // EQUIVALENT TO with vertical line
	{"nvbrtri", {'\u29d0', '\u0338'}, 2}, // VERTICAL BAR BESIDE RIGHT TRIANGLE with slash
	{"nvdash", {'\u22ac', 0}, 1}, // DOES NOT PROVE
	{"nvge", {'\u2265', '\u20d2'}, 2}, // GREATER-THAN OR EQUAL TO with vertical line
	{"nvgt", {'>', '\u20d2'}, 2}, // GREATER-THAN SIGN with vertical line
	{"nvinfin", {'\u29de', 0}, 1}, // INFINITY NEGATED WITH VERTICAL BAR
	{"nvlArr", {'\u2902', 0}, 1}, // LEFTWARDS DOUBLE ARROW WITH VERTICAL STROKE
	{"nvle", {'\u2264', '\u20d2'}, 2}, // LESS-THAN OR EQUAL TO with vertical line
	{"nvlt", {'<', '\u20d2'}, 2}, // LESS-THAN SIGN with vertical line
	{"nvltrie", {'\u22b4', '\u20d2'}, 2}, // NORMAL SUBGROUP OF OR EQUAL TO with vertical line
	{"nvrArr", {'\u2903', 0}, 1}, // RIGHTWARDS DOUBLE ARROW WITH VERTICAL STROKE
	{"nvrtrie", {'\u22b5', '\u20d2'}, 2}, // CONTAINS AS NORMAL SUBGROUP OR EQUAL TO with vertical line
	{"nvsim", {'\u223c', '\u20d2'}, 2}, // TILDE OPERATOR with vertical line
	{"nwArr", {'\u21d6', 0}, 1}, // NORTH WEST DOUBLE ARROW
	{"nwarhk", {'\u2923', 0}, 1}, // NORTH WEST ARROW WITH HOOK
	{"nwarr", {'\u2196', 0}, 1}, // NORTH WEST ARROW
	{"nwarrow", {'\u2196', 0}, 1}, // NORTH WEST ARROW
	{"nwnear", {'\u2927', 0}, 1}, // NORTH WEST ARROW AND NORTH EAST ARROW
	{"nwonearr", {'\u2932', 0}, 1}, // NORTH WEST ARROW CROSSING NORTH EAST ARROW
	{"nwsesarr", {'\u2921', 0}, 1}, // NORTH WEST AND SOUTH EAST ARROW
	{"oS", {'\u24c8', 0}, 1}, // CIRCLED LATIN CAPITAL LETTER S
	{"oacgr", {'\u03cc', 0}, 1}, // GREEK SMALL LETTER OMICRON WITH TONOS
	{"oacute", {'ó', 0}, 1}, // LATIN SMALL LETTER O WITH ACUTE
	{"oast", {'\u229b', 0}, 1}, // CIRCLED ASTERISK OPERATOR
	{"obsol", {'\u29b8', 0}, 1}, // CIRCLED REVERSE SOLIDUS
	{"ocir", {'\u229a', 0}, 1}, // CIRCLED RING OPERATOR
	{"ocirc", {'ô', 0}, 1}, // LATIN SMALL LETTER O WITH CIRCUMFLEX
	{"ocy", {'\u043e', 0}, 1}, // CYRILLIC SMALL LETTER O
	{"odash", {'\u229d', 0}, 1}, // CIRCLED DASH
	{"odblac", {'\u0151', 0}, 1}, // LATIN SMALL LETTER O WITH DOUBLE ACUTE
	{"odiv", {'\u2a38', 0}, 1}, // CIRCLED DIVISION SIGN
	{"odot", {'\u2299', 0}, 1}, // CIRCLED DOT OPERATOR
	{"odsold", {'\u29bc', 0}, 1}, // CIRCLED ANTICLOCKWISE-ROTATED DIVISION SIGN
	{"oelig", {'\u0153', 0}, 1}, // LATIN SMALL LIGATURE OE
	{"ofcir", {'\u29bf', 0}, 1}, // CIRCLED BULLET
	{"ofr", {'\U0001d52c', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL O
	{"ogon", {'\u02db', 0}, 1}, // OGONEK
	{"ogr", {'\u03bf', 0}, 1}, // GREEK SMALL LETTER OMICRON
	{"ograve", {'ò', 0}, 1}, // LATIN SMALL LETTER O WITH GRAVE
	{"ogt", {'\u29c1', 0}, 1}, // CIRCLED GREATER-THAN
	{"ohacgr", {'\u03ce', 0}, 1}, // GREEK SMALL LETTER OMEGA WITH TONOS
	{"ohbar", {'\u29b5', 0}, 1}, // CIRCLE WITH HORIZONTAL BAR
	{"ohgr", {'\u03c9', 0}, 1}, // GREEK SMALL LETTER OMEGA
	{"ohm", {'\u03a9', 0}, 1}, // GREEK CAPITAL LETTER OMEGA
	{"oint", {'\u222e', 0}, 1}, // CONTOUR INTEGRAL
	{"olarr", {'\u21ba', 0}, 1}, // ANTICLOCKWISE OPEN CIRCLE ARROW
	{"olcir", {'\u29be', 0}, 1}, // CIRCLED WHITE BULLET
	{"olcross", {'\u29bb', 0}, 1}, // CIRCLE WITH SUPERIMPOSED X
	{"oline", {'\u203e', 0}, 1}, // OVERLINE
	{"olt", {'\u29c0', 0}, 1}, // CIRCLED LESS-THAN
	{"omacr", {'\u014d', 0}, 1}, // LATIN SMALL LETTER O WITH MACRON
	{"omega", {'\u03c9', 0}, 1}, // GREEK SMALL LETTER OMEGA
	{"omicron", {'\u03bf', 0}, 1}, // GREEK SMALL LETTER OMICRON
	{"omid", {'\u29b6', 0}, 1}, // CIRCLED VERTICAL BAR
	{"ominus", {'\u2296', 0}, 1}, // CIRCLED MINUS
	{"oopf", {'\U0001d560', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL O
	{"opar", {'\u29b7', 0}, 1}, // CIRCLED PARALLEL
	{"operp", {'\u29b9', 0}, 1}, // CIRCLED PERPENDICULAR
	{"opfgamma", {'\u213d', 0}, 1}, // DOUBLE-STRUCK SMALL GAMMA
	{"opfpi", {'\u213f', 0}, 1}, // DOUBLE-STRUCK CAPITAL PI
	{"opfsum", {'\u2140', 0}, 1}, // DOUBLE-STRUCK N-ARY SUMMATION
	{"oplus", {'\u2295', 0}, 1}, // CIRCLED PLUS
	{"or", {'\u2228', 0}, 1}, // LOGICAL OR
	{"orarr", {'\u21bb', 0}, 1}, // CLOCKWISE OPEN CIRCLE ARROW
	{"ord", {'\u2a5d', 0}, 1}, // LOGICAL OR WITH HORIZONTAL DASH
	{"order", {'\u2134', 0}, 1}, // SCRIPT SMALL O
	{"orderof", {'\u2134', 0}, 1}, // SCRIPT SMALL O
	{"ordf", {'ª', 0}, 1}, // FEMININE ORDINAL INDICATOR
	{"ordm", {'º', 0}, 1}, // MASCULINE ORDINAL INDICATOR
	{"origof", {'\u22b6', 0}, 1}, // ORIGINAL OF
	{"oror", {'\u2a56', 0}, 1}, // TWO INTERSECTING LOGICAL OR
	{"orslope", {'\u2a57', 0}, 1}, // SLOPING LARGE OR
	{"orv", {'\u2a5b', 0}, 1}, // LOGICAL OR WITH MIDDLE STEM
	{"oscr", {'\u2134', 0}, 1}, // SCRIPT SMALL O
	{"oslash", {'ø', 0}, 1}, // LATIN SMALL LETTER O WITH STROKE
	{"osol", {'\u2298', 0}, 1}, // CIRCLED DIVISION SLASH
	{"otilde", {'õ', 0}, 1}, // LATIN SMALL LETTER O WITH TILDE
	{"otimes", {'\u2297', 0}, 1}, // CIRCLED TIMES
	{"otimesas", {'\u2a36', 0}, 1}, // CIRCLED MULTIPLICATION SIGN WITH CIRCUMFLEX ACCENT
	{"ouml", {'ö', 0}, 1}, // LATIN SMALL LETTER O WITH DIAERESIS
	{"ovbar", {'\u233d', 0}, 1}, // APL FUNCTIONAL SYMBOL CIRCLE STILE
	{"ovrbrk", {'\u23b4', 0}, 1}, // TOP SQUARE BRACKET
	{"ovrcub", {'\u23de', 0}, 1}, // TOP CURLY BRACKET
	{"ovrpar", {'\u23dc', 0}, 1}, // TOP PARENTHESIS
	{"oxuarr", {'\u29bd', 0}, 1}, // UP ARROW THROUGH CIRCLE
	{"par", {'\u2225', 0}, 1}, // PARALLEL TO
	{"para", {'¶', 0}, 1}, // PILCROW SIGN
	{"parallel", {'\u2225', 0}, 1}, // PARALLEL TO
	{"parsim", {'\u2af3', 0}, 1}, // PARALLEL WITH TILDE OPERATOR
	{"parsl", {'\u2afd', 0}, 1}, // DOUBLE SOLIDUS OPERATOR
	{"part", {'\u2202', 0}, 1}, // PARTIAL DIFFERENTIAL
	{"pcy", {'\u043f', 0}, 1}, // CYRILLIC SMALL LETTER PE
	{"percnt", {'%', 0}, 1}, // PERCENT SIGN
	{"period", {'.', 0}, 1}, // FULL STOP
	{"permil", {'\u2030', 0}, 1}, // PER MILLE SIGN
	{"perp", {'\u22a5', 0}, 1}, // UP TACK
	{"pertenk", {'\u2031', 0}, 1}, // PER TEN THOUSAND SIGN
	{"pfr", {'\U0001d52d', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL P
	{"pgr", {'\u03c0', 0}, 1}, // GREEK SMALL LETTER PI
	{"phgr", {'\u03c6', 0}, 1}, // GREEK SMALL LETTER PHI
	{"phi", {'\u03c6', 0}, 1}, // GREEK SMALL LETTER PHI
	{"phis", {'\u03d5', 0}, 1}, // GREEK PHI SYMBOL
	{"phiv", {'\u03d5', 0}, 1}, // GREEK PHI SYMBOL
	{"phmmat", {'\u2133', 0}, 1}, // SCRIPT CAPITAL M
	{"phone", {'\u260e', 0}, 1}, // BLACK TELEPHONE
	{"pi", {'\u03c0', 0}, 1}, // GREEK SMALL LETTER PI
	{"pitchfork", {'\u22d4', 0}, 1}, // PITCHFORK
	{"piv", {'\u03d6', 0}, 1}, // GREEK PI SYMBOL
	{"planck", {'\u210f', 0}, 1}, // PLANCK CONSTANT OVER TWO PI
	{"planckh", {'\u210e', 0}, 1}, // PLANCK CONSTANT
	{"plankv", {'\u210f', 0}, 1}, // PLANCK CONSTANT OVER TWO PI
	{"plus", {'+', 0}, 1}, // PLUS SIGN
	{"plusacir", {'\u2a23', 0}, 1}, // PLUS SIGN WITH CIRCUMFLEX ACCENT ABOVE
	{"plusb", {'\u229e', 0}, 1}, // SQUARED PLUS
	{"pluscir", {'\u2a22', 0}, 1}, // PLUS SIGN WITH SMALL CIRCLE ABOVE
	{"plusdo", {'\u2214', 0}, 1}, // DOT PLUS
	{"plusdu", {'\u2a25', 0}, 1}, // PLUS SIGN WITH DOT BELOW
	{"pluse", {'\u2a72', 0}, 1}, // PLUS SIGN ABOVE EQUALS SIGN
	{"plusmn", {'±', 0}, 1}, // PLUS-MINUS SIGN
	{"plussim", {'\u2a26', 0}, 1}, // PLUS SIGN WITH TILDE BELOW
	{"plustrif", {'\u2a28', 0}, 1}, // PLUS SIGN WITH BLACK TRIANGLE
	{"plustwo", {'\u2a27', 0}, 1}, // PLUS SIGN WITH SUBSCRIPT TWO
	{"pm", {'±', 0}, 1}, // PLUS-MINUS SIGN
	{"pointint", {'\u2a15', 0}, 1}, // INTEGRAL AROUND A POINT OPERATOR
	{"popf", {'\U0001d561', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL P
	{"pound", {'£', 0}, 1}, // POUND SIGN
	{"pr", {'\u227a', 0}, 1}, // PRECEDES
	{"prE", {'\u2ab3', 0}, 1}, // PRECEDES ABOVE EQUALS SIGN
	{"prap", {'\u2ab7', 0}, 1}, // PRECEDES ABOVE ALMOST EQUAL TO
	{"prcue", {'\u227c', 0}, 1}, // PRECEDES OR EQUAL TO
	{"pre", {'\u2aaf', 0}, 1}, // PRECEDES ABOVE SINGLE-LINE EQUALS SIGN
	{"prec", {'\u227a', 0}, 1}, // PRECEDES
	{"precapprox", {'\u2ab7', 0}, 1}, // PRECEDES ABOVE ALMOST EQUAL TO
	{"preccurlyeq", {'\u227c', 0}, 1}, // PRECEDES OR EQUAL TO
	{"preceq", {'\u2aaf', 0}, 1}, // PRECEDES ABOVE SINGLE-LINE EQUALS SIGN
	{"precnapprox", {'\u2ab9', 0}, 1}, // PRECEDES ABOVE NOT ALMOST EQUAL TO
	{"precneqq", {'\u2ab5', 0}, 1}, // PRECEDES ABOVE NOT EQUAL TO
	{"precnsim", {'\u22e8', 0}, 1}, // PRECEDES BUT NOT EQUIVALENT TO
	{"precsim", {'\u227e', 0}, 1}, // PRECEDES OR EQUIVALENT TO
	{"prime", {'\u2032', 0}, 1}, // PRIME
	{"primes", {'\u2119', 0}, 1}, // DOUBLE-STRUCK CAPITAL P
	{"prnE", {'\u2ab5', 0}, 1}, // PRECEDES ABOVE NOT EQUAL TO
	{"prnap", {'\u2ab9', 0}, 1}, // PRECEDES ABOVE NOT ALMOST EQUAL TO
	{"prnsim", {'\u22e8', 0}, 1}, // PRECEDES BUT NOT EQUIVALENT TO
	{"prod", {'\u220f', 0}, 1}, // N-ARY PRODUCT
	{"profalar", {'\u232e', 0}, 1}, // ALL AROUND-PROFILE
	{"profline", {'\u2312', 0}, 1}, // ARC
	{"profsurf", {'\u2313', 0}, 1}, // SEGMENT
	{"prop", {'\u221d', 0}, 1}, // PROPORTIONAL TO
	{"propto", {'\u221d', 0}, 1}, // PROPORTIONAL TO
	{"prsim", {'\u227e', 0}, 1}, // PRECEDES OR EQUIVALENT TO
	{"prurel", {'\u22b0', 0}, 1}, // PRECEDES UNDER RELATION
	{"pscr", {'\U0001d4c5', 0}, 1}, // MATHEMATICAL SCRIPT SMALL P
	{"psgr", {'\u03c8', 0}, 1}, // GREEK SMALL LETTER PSI
	{"psi", {'\u03c8', 0}, 1}, // GREEK SMALL LETTER PSI
	{"puncsp", {'\u2008', 0}, 1}, // PUNCTUATION SPACE
	{"qfr", {'\U0001d52e', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL Q
	{"qint", {'\u2a0c', 0}, 1}, // QUADRUPLE INTEGRAL OPERATOR
	{"qopf", {'\U0001d562', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL Q
	{"qprime", {'\u2057', 0}, 1}, // QUADRUPLE PRIME
	{"qscr", {'\U0001d4c6', 0}, 1}, // MATHEMATICAL SCRIPT SMALL Q
	{"quaternions", {'\u210d', 0}, 1}, // DOUBLE-STRUCK CAPITAL H
	{"quatint", {'\u2a16', 0}, 1}, // QUATERNION INTEGRAL OPERATOR
	{"quest", {'?', 0}, 1}, // QUESTION MARK
	{"questeq", {'\u225f', 0}, 1}, // QUESTIONED EQUAL TO
	{"quot", {'"', 0}, 1}, // QUOTATION MARK
	{"rAarr", {'\u21db', 0}, 1}, // RIGHTWARDS TRIPLE ARROW
	{"rArr", {'\u21d2', 0}, 1}, // RIGHTWARDS DOUBLE ARROW
	{"rAtail", {'\u291c', 0}, 1}, // RIGHTWARDS DOUBLE ARROW-TAIL
	{"rBarr", {'\u290f', 0}, 1}, // RIGHTWARDS TRIPLE DASH ARROW
	{"rHar", {'\u2964', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UP ABOVE RIGHTWARDS HARPOON WITH BARB DOWN
	{"race", {'\u223d', '\u0331'}, 2}, // REVERSED TILDE with underline
	{"racute", {'\u0155', 0}, 1}, // LATIN SMALL LETTER R WITH ACUTE
	{"radic", {'\u221a', 0}, 1}, // SQUARE ROOT
	{"raemptyv", {'\u29b3', 0}, 1}, // EMPTY SET WITH RIGHT ARROW ABOVE
	{"rang", {'\u27e9', 0}, 1}, // MATHEMATICAL RIGHT ANGLE BRACKET
	{"rangd", {'\u2992', 0}, 1}, // RIGHT ANGLE BRACKET WITH DOT
	{"range", {'\u29a5', 0}, 1}, // REVERSED ANGLE WITH UNDERBAR
	{"rangle", {'\u27e9', 0}, 1}, // MATHEMATICAL RIGHT ANGLE BRACKET
	{"raquo", {'»', 0}, 1}, // RIGHT-POINTING DOUBLE ANGLE QUOTATION MARK
	{"rarr", {'\u2192', 0}, 1}, // RIGHTWARDS ARROW
	{"rarr2", {'\u21c9', 0}, 1}, // RIGHTWARDS PAIRED ARROWS
	{"rarr3", {'\u21f6', 0}, 1}, // THREE RIGHTWARDS ARROWS
	{"rarrap", {'\u2975', 0}, 1}, // RIGHTWARDS ARROW ABOVE ALMOST EQUAL TO
	{"rarrb", {'\u21e5', 0}, 1}, // RIGHTWARDS ARROW TO BAR
	{"rarrbfs", {'\u2920', 0}, 1}, // RIGHTWARDS ARROW FROM BAR TO BLACK DIAMOND
	{"rarrc", {'\u2933', 0}, 1}, // WAVE ARROW POINTING DIRECTLY RIGHT
	{"rarrfs", {'\u291e', 0}, 1}, // RIGHTWARDS ARROW TO BLACK DIAMOND
	{"rarrhk", {'\u21aa', 0}, 1}, // RIGHTWARDS ARROW WITH HOOK
	{"rarrlp", {'\u21ac', 0}, 1}, // RIGHTWARDS ARROW WITH LOOP
	{"rarrpl", {'\u2945', 0}, 1}, // RIGHTWARDS ARROW WITH PLUS BELOW
	{"rarrsim", {'\u2974', 0}, 1}, // RIGHTWARDS ARROW ABOVE TILDE OPERATOR
	{"rarrtl", {'\u21a3', 0}, 1}, // RIGHTWARDS ARROW WITH TAIL
	{"rarrw", {'\u219d', 0}, 1}, // RIGHTWARDS WAVE ARROW
	{"rarrx", {'\u2947', 0}, 1}, // RIGHTWARDS ARROW THROUGH X
	{"ratail", {'\u291a', 0}, 1}, // RIGHTWARDS ARROW-TAIL
	{"ratio", {'\u2236', 0}, 1}, // RATIO
	{"rationals", {'\u211a', 0}, 1}, // DOUBLE-STRUCK CAPITAL Q
	{"rbarr", {'\u290d', 0}, 1}, // RIGHTWARDS DOUBLE DASH ARROW
	{"rbbrk", {'\u2773', 0}, 1}, // LIGHT RIGHT TORTOISE SHELL BRACKET ORNAMENT
	{"rbrace", {'}', 0}, 1}, // RIGHT CURLY BRACKET
	{"rbrack", {']', 0}, 1}, // RIGHT SQUARE BRACKET
	{"rbrke", {'\u298c', 0}, 1}, // RIGHT SQUARE BRACKET WITH UNDERBAR
	{"rbrksld", {'\u298e', 0}, 1}, // RIGHT SQUARE BRACKET WITH TICK IN BOTTOM CORNER
	{"rbrkslu", {'\u2990', 0}, 1}, // RIGHT SQUARE BRACKET WITH TICK IN TOP CORNER
	{"rcaron", {'\u0159', 0}, 1}, // LATIN SMALL LETTER R WITH CARON
	{"rcedil", {'\u0157', 0}, 1}, // LATIN SMALL LETTER R WITH CEDILLA
	{"rceil", {'\u2309', 0}, 1}, // RIGHT CEILING
	{"rcub", {'}', 0}, 1}, // RIGHT CURLY BRACKET
	{"rcy", {'\u0440', 0}, 1}, // CYRILLIC SMALL LETTER ER
	{"rdca", {'\u2937', 0}, 1}, // ARROW POINTING DOWNWARDS THEN CURVING RIGHTWARDS
	{"rdharb", {'\u2957', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWN TO BAR
	{"rdiag", {'\u2571', 0}, 1}, // BOX DRAWINGS LIGHT DIAGONAL UPPER RIGHT TO LOWER LEFT
	{"rdiofdi", {'\u292b', 0}, 1}, // RISING DIAGONAL CROSSING FALLING DIAGONAL
	{"rdldhar", {'\u2969', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWN ABOVE LEFTWARDS HARPOON WITH BARB DOWN
	{"rdosearr", {'\u2930', 0}, 1}, // RISING DIAGONAL CROSSING SOUTH EAST ARROW
	{"rdquo", {'\u201d', 0}, 1}, // RIGHT DOUBLE QUOTATION MARK
	{"rdquor", {'\u201d', 0}, 1}, // RIGHT DOUBLE QUOTATION MARK
	{"rdsh", {'\u21b3', 0}, 1}, // DOWNWARDS ARROW WITH TIP RIGHTWARDS
	{"real", {'\u211c', 0}, 1}, // BLACK-LETTER CAPITAL R
	{"realine", {'\u211b', 0}, 1}, // SCRIPT CAPITAL R
	{"realpart", {'\u211c', 0}, 1}, // BLACK-LETTER CAPITAL R
	{"reals", {'\u211d', 0}, 1}, // DOUBLE-STRUCK CAPITAL R
	{"rect", {'\u25ad', 0}, 1}, // WHITE RECTANGLE
	{"reg", {'®', 0}, 1}, // REGISTERED SIGN
	{"rfbowtie", {'\u29d2', 0}, 1}, // BOWTIE WITH RIGHT HALF BLACK
	{"rfisht", {'\u297d', 0}, 1}, // RIGHT FISH TAIL
	{"rfloor", {'\u230b', 0}, 1}, // RIGHT FLOOR
	{"rfr", {'\U0001d52f', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL R
	{"rftimes", {'\u29d5', 0}, 1}, // TIMES WITH RIGHT HALF BLACK
	{"rgr", {'\u03c1', 0}, 1}, // GREEK SMALL LETTER RHO
	{"rhard", {'\u21c1', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWNWARDS
	{"rharu", {'\u21c0', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UPWARDS
	{"rharul", {'\u296c', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UP ABOVE LONG DASH
	{"rho", {'\u03c1', 0}, 1}, // GREEK SMALL LETTER RHO
	{"rhov", {'\u03f1', 0}, 1}, // GREEK RHO SYMBOL
	{"rightarrow", {'\u2192', 0}, 1}, // RIGHTWARDS ARROW
	{"rightarrowtail", {'\u21a3', 0}, 1}, // RIGHTWARDS ARROW WITH TAIL
	{"rightharpoondown", {'\u21c1', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB DOWNWARDS
	{"rightharpoonup", {'\u21c0', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UPWARDS
	{"rightleftarrows", {'\u21c4', 0}, 1}, // RIGHTWARDS ARROW OVER LEFTWARDS ARROW
	{"rightleftharpoons", {'\u21cc', 0}, 1}, // RIGHTWARDS HARPOON OVER LEFTWARDS HARPOON
	{"rightrightarrows", {'\u21c9', 0}, 1}, // RIGHTWARDS PAIRED ARROWS
	{"rightsquigarrow", {'\u219d', 0}, 1}, // RIGHTWARDS WAVE ARROW
	{"rightthreetimes", {'\u22cc', 0}, 1}, // RIGHT SEMIDIRECT PRODUCT
	{"rimply", {'\u2970', 0}, 1}, // RIGHT DOUBLE ARROW WITH ROUNDED HEAD
	{"ring", {'\u02da', 0}, 1}, // RING ABOVE
	{"risingdotseq", {'\u2253', 0}, 1}, // IMAGE OF OR APPROXIMATELY EQUAL TO
	{"rlarr", {'\u21c4', 0}, 1}, // RIGHTWARDS ARROW OVER LEFTWARDS ARROW
	{"rlarr2", {'\u21c4', 0}, 1}, // RIGHTWARDS ARROW OVER LEFTWARDS ARROW
	{"rlhar", {'\u21cc', 0}, 1}, // RIGHTWARDS HARPOON OVER LEFTWARDS HARPOON
	{"rlhar2", {'\u21cc', 0}, 1}, // RIGHTWARDS HARPOON OVER LEFTWARDS HARPOON
	{"rlm", {'\u200f', 0}, 1}, // RIGHT-TO-LEFT MARK
	{"rmoust", {'\u23b1', 0}, 1}, // UPPER RIGHT OR LOWER LEFT CURLY BRACKET SECTION
	{"rmoustache", {'\u23b1', 0}, 1}, // UPPER RIGHT OR LOWER LEFT CURLY BRACKET SECTION
	{"rnmid", {'\u2aee', 0}, 1}, // DOES NOT DIVIDE WITH REVERSED NEGATION SLASH
	{"roang", {'\u27ed', 0}, 1}, // MATHEMATICAL RIGHT WHITE TORTOISE SHELL BRACKET
	{"roarr", {'\u21fe', 0}, 1}, // RIGHTWARDS OPEN-HEADED ARROW
	{"robrk", {'\u27e7', 0}, 1}, // MATHEMATICAL RIGHT WHITE SQUARE BRACKET
	{"rocub", {'\u2984', 0}, 1}, // RIGHT WHITE CURLY BRACKET
	{"ropar", {'\u2986', 0}, 1}, // RIGHT WHITE PARENTHESIS
	{"ropf", {'\U0001d563', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL R
	{"roplus", {'\u2a2e', 0}, 1}, // PLUS SIGN IN RIGHT HALF CIRCLE
	{"rotimes", {'\u2a35', 0}, 1}, // MULTIPLICATION SIGN IN RIGHT HALF CIRCLE
	{"rpar", {')', 0}, 1}, // RIGHT PARENTHESIS
	{"rpargt", {'\u2994', 0}, 1}, // RIGHT ARC GREATER-THAN BRACKET
	{"rppolint", {'\u2a12', 0}, 1}, // LINE INTEGRATION WITH RECTANGULAR PATH AROUND POLE
	{"rrarr", {'\u21c9', 0}, 1}, // RIGHTWARDS PAIRED ARROWS
	{"rsaquo", {'\u203a', 0}, 1}, // SINGLE RIGHT-POINTING ANGLE QUOTATION MARK
	{"rscr", {'\U0001d4c7', 0}, 1}, // MATHEMATICAL SCRIPT SMALL R
	{"rsh", {'\u21b1', 0}, 1}, // UPWARDS ARROW WITH TIP RIGHTWARDS
	{"rsolbar", {'\u29f7', 0}, 1}, // REVERSE SOLIDUS WITH HORIZONTAL STROKE
	{"rsqb", {']', 0}, 1}, // RIGHT SQUARE BRACKET
	{"rsquo", {'\u2019', 0}, 1}, // RIGHT SINGLE QUOTATION MARK
	{"rsquor", {'\u2019', 0}, 1}, // RIGHT SINGLE QUOTATION MARK
	{"rthree", {'\u22cc', 0}, 1}, // RIGHT SEMIDIRECT PRODUCT
	{"rtimes", {'\u22ca', 0}, 1}, // RIGHT NORMAL FACTOR SEMIDIRECT PRODUCT
	{"rtri", {'\u25b9', 0}, 1}, // WHITE RIGHT-POINTING SMALL TRIANGLE
	{"rtrie", {'\u22b5', 0}, 1}, // CONTAINS AS NORMAL SUBGROUP OR EQUAL TO
	{"rtrif", {'\u25b8', 0}, 1}, // BLACK RIGHT-POINTING SMALL TRIANGLE
	{"rtriltri", {'\u29ce', 0}, 1}, // RIGHT TRIANGLE ABOVE LEFT TRIANGLE
	{"ruharb", {'\u2953', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UP TO BAR
	{"ruluhar", {'\u2968', 0}, 1}, // RIGHTWARDS HARPOON WITH BARB UP ABOVE LEFTWARDS HARPOON WITH BARB UP
	{"rx", {'\u211e', 0}, 1}, // PRESCRIPTION TAKE
	{"sacute", {'\u015b', 0}, 1}, // LATIN SMALL LETTER S WITH ACUTE
	{"samalg", {'\u2210', 0}, 1}, // N-ARY COPRODUCT
	{"sampi", {'\u03e0', 0}, 1}, // GREEK LETTER SAMPI
	{"sbquo", {'\u201a', 0}, 1}, // SINGLE LOW-9 QUOTATION MARK
	{"sbsol", {'\ufe68', 0}, 1}, // SMALL REVERSE SOLIDUS
	{"sc", {'\u227b', 0}, 1}, // SUCCEEDS
	{"scE", {'\u2ab4', 0}, 1}, // SUCCEEDS ABOVE EQUALS SIGN
	{"scap", {'\u2ab8', 0}, 1}, // SUCCEEDS ABOVE ALMOST EQUAL TO
	{"scaron", {'\u0161', 0}, 1}, // LATIN SMALL LETTER S WITH CARON
	{"sccue", {'\u227d', 0}, 1}, // SUCCEEDS OR EQUAL TO
	{"sce", {'\u2ab0', 0}, 1}, // SUCCEEDS ABOVE SINGLE-LINE EQUALS SIGN
	{"scedil", {'\u015f', 0}, 1}, // LATIN SMALL LETTER S WITH CEDILLA
	{"scirc", {'\u015d', 0}, 1}, // LATIN SMALL LETTER S WITH CIRCUMFLEX
	{"scnE", {'\u2ab6', 0}, 1}, // SUCCEEDS ABOVE NOT EQUAL TO
	{"scnap", {'\u2aba', 0}, 1}, // SUCCEEDS ABOVE NOT ALMOST EQUAL TO
	{"scnsim", {'\u22e9', 0}, 1}, // SUCCEEDS BUT NOT EQUIVALENT TO
	{"scpolint", {'\u2a13', 0}, 1}, // LINE INTEGRATION WITH SEMICIRCULAR PATH AROUND POLE
	{"scsim", {'\u227f', 0}, 1}, // SUCCEEDS OR EQUIVALENT TO
	{"scy", {'\u0441', 0}, 1}, // CYRILLIC SMALL LETTER ES
	{"sdot", {'\u22c5', 0}, 1}, // DOT OPERATOR
	{"sdotb", {'\u22a1', 0}, 1}, // SQUARED DOT OPERATOR
	{"sdote", {'\u2a66', 0}, 1}, // EQUALS SIGN WITH DOT BELOW
	{"seArr", {'\u21d8', 0}, 1}, // SOUTH EAST DOUBLE ARROW
	{"searhk", {'\u2925', 0}, 1}, // SOUTH EAST ARROW WITH HOOK
	{"searr", {'\u2198', 0}, 1}, // SOUTH EAST ARROW
	{"searrow", {'\u2198', 0}, 1}, // SOUTH EAST ARROW
	{"sect", {'§', 0}, 1}, // SECTION SIGN
	{"semi", {';', 0}, 1}, // SEMICOLON
	{"seonearr", {'\u292d', 0}, 1}, // SOUTH EAST ARROW CROSSING NORTH EAST ARROW
	{"seswar", {'\u2929', 0}, 1}, // SOUTH EAST ARROW AND SOUTH WEST ARROW
	{"setminus", {'\u2216', 0}, 1}, // SET MINUS
	{"setmn", {'\u2216', 0}, 1}, // SET MINUS
	{"sext", {'\u2736', 0}, 1}, // SIX POINTED BLACK STAR
	{"sfgr", {'\u03c2', 0}, 1}, // GREEK SMALL LETTER FINAL SIGMA
	{"sfr", {'\U0001d530', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL S
	{"sfrown", {'\u2322', 0}, 1}, // FROWN
	{"sgr", {'\u03c3', 0}, 1}, // GREEK SMALL LETTER SIGMA
	{"sharp", {'\u266f', 0}, 1}, // MUSIC SHARP SIGN
	{"shchcy", {'\u0449', 0}, 1}, // CYRILLIC SMALL LETTER SHCHA
	{"shcy", {'\u0448', 0}, 1}, // CYRILLIC SMALL LETTER SHA
	{"shortmid", {'\u2223', 0}, 1}, // DIVIDES
	{"shortparallel", {'\u2225', 0}, 1}, // PARALLEL TO
	{"shuffle", {'\u29e2', 0}, 1}, // SHUFFLE PRODUCT
	{"shy", {'\u00ad', 0}, 1}, // SOFT HYPHEN
	{"sigma", {'\u03c3', 0}, 1}, // GREEK SMALL LETTER SIGMA
	{"sigmaf", {'\u03c2', 0}, 1}, // GREEK SMALL LETTER FINAL SIGMA
	{"sigmav", {'\u03c2', 0}, 1}, // GREEK SMALL LETTER FINAL SIGMA
	{"sim", {'\u223c', 0}, 1}, // TILDE OPERATOR
	{"simdot", {'\u2a6a', 0}, 1}, // TILDE OPERATOR WITH DOT ABOVE
	{"sime", {'\u2243', 0}, 1}, // ASYMPTOTICALLY EQUAL TO
	{"simeq", {'\u2243', 0}, 1}, // ASYMPTOTICALLY EQUAL TO
	{"simg", {'\u2a9e', 0}, 1}, // SIMILAR OR GREATER-THAN
	{"simgE", {'\u2aa0', 0}, 1}, // SIMILAR ABOVE GREATER-THAN ABOVE EQUALS SIGN
	{"siml", {'\u2a9d', 0}, 1}, // SIMILAR OR LESS-THAN
	{"simlE", {'\u2a9f', 0}, 1}, // SIMILAR ABOVE LESS-THAN ABOVE EQUALS SIGN
	{"simne", {'\u2246', 0}, 1}, // APPROXIMATELY BUT NOT ACTUALLY EQUAL TO
	{"simplus", {'\u2a24', 0}, 1}, // PLUS SIGN WITH TILDE ABOVE
	{"simrarr", {'\u2972', 0}, 1}, // TILDE OPERATOR ABOVE RIGHTWARDS ARROW
	{"slarr", {'\u2190', 0}, 1}, // LEFTWARDS ARROW
	{"slint", {'\u2a0f', 0}, 1}, // INTEGRAL AVERAGE WITH SLASH
	{"smallsetminus", {'\u2216', 0}, 1}, // SET MINUS
	{"smashp", {'\u2a33', 0}, 1}, // SMASH PRODUCT
	{"smeparsl", {'\u29e4', 0}, 1}, // EQUALS SIGN AND SLANTED PARALLEL WITH TILDE ABOVE
	{"smid", {'\u2223', 0}, 1}, // DIVIDES
	{"smile", {'\u2323', 0}, 1}, // SMILE
	{"smt", {'\u2aaa', 0}, 1}, // SMALLER THAN
	{"smte", {'\u2aac', 0}, 1}, // SMALLER THAN OR EQUAL TO
	{"smtes", {'\u2aac', '\ufe00'}, 2}, // SMALLER THAN OR slanted EQUAL
	{"softcy", {'\u044c', 0}, 1}, // CYRILLIC SMALL LETTER SOFT SIGN
	{"sol", {'/', 0}, 1}, // SOLIDUS
	{"solb", {'\u29c4', 0}, 1}, // SQUARED RISING DIAGONAL SLASH
	{"solbar", {'\u233f', 0}, 1}, // APL FUNCTIONAL SYMBOL SLASH BAR
	{"sopf", {'\U0001d564', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL S
	{"spades", {'\u2660', 0}, 1}, // BLACK SPADE SUIT
	{"spadesuit", {'\u2660', 0}, 1}, // BLACK SPADE SUIT
	{"spar", {'\u2225', 0}, 1}, // PARALLEL TO
	{"sqcap", {'\u2293', 0}, 1}, // SQUARE CAP
	{"sqcaps", {'\u2293', '\ufe00'}, 2}, // SQUARE CAP with serifs
	{"sqcup", {'\u2294', 0}, 1}, // SQUARE CUP
	{"sqcups", {'\u2294', '\ufe00'}, 2}, // SQUARE CUP with serifs
	{"sqsub", {'\u228f', 0}, 1}, // SQUARE IMAGE OF
	{"sqsube", {'\u2291', 0}, 1}, // SQUARE IMAGE OF OR EQUAL TO
	{"sqsubset", {'\u228f', 0}, 1}, // SQUARE IMAGE OF
	{"sqsubseteq", {'\u2291', 0}, 1}, // SQUARE IMAGE OF OR EQUAL TO
	{"sqsup", {'\u2290', 0}, 1}, // SQUARE ORIGINAL OF
	{"sqsupe", {'\u2292', 0}, 1}, // SQUARE ORIGINAL OF OR EQUAL TO
	{"sqsupset", {'\u2290', 0}, 1}, // SQUARE ORIGINAL OF
	{"sqsupseteq", {'\u2292', 0}, 1}, // SQUARE ORIGINAL OF OR EQUAL TO
	{"squ", {'\u25a1', 0}, 1}, // WHITE SQUARE
	{"square", {'\u25a1', 0}, 1}, // WHITE SQUARE
	{"squarf", {'\u25aa', 0}, 1}, // BLACK SMALL SQUARE
	{"squb", {'\u29c8', 0}, 1}, // SQUARED SQUARE
	{"squerr", {'\u29ee', 0}, 1}, // ERROR-BARRED WHITE SQUARE
	{"squf", {'\u25aa', 0}, 1}, // BLACK SMALL SQUARE
	{"squferr", {'\u29ef', 0}, 1}, // ERROR-BARRED BLACK SQUARE
	{"srarr", {'\u2192', 0}, 1}, // RIGHTWARDS ARROW
	{"sscr", {'\U0001d4c8', 0}, 1}, // MATHEMATICAL SCRIPT SMALL S
	{"ssetmn", {'\u2216', 0}, 1}, // SET MINUS
	{"ssmile", {'\u2323', 0}, 1}, // SMILE
	{"sstarf", {'\u22c6', 0}, 1}, // STAR OPERATOR
	{"star", {'\u2606', 0}, 1}, // WHITE STAR
	{"starf", {'\u2605', 0}, 1}, // BLACK STAR
	{"stigma", {'\u03da', 0}, 1}, // GREEK LETTER STIGMA
	{"straightepsilon", {'\u03f5', 0}, 1}, // GREEK LUNATE EPSILON SYMBOL
	{"straightphi", {'\u03d5', 0}, 1}, // GREEK PHI SYMBOL
	{"strns", {'¯', 0}, 1}, // MACRON
	{"sub", {'\u2282', 0}, 1}, // SUBSET OF
	{"subE", {'\u2ac5', 0}, 1}, // SUBSET OF ABOVE EQUALS SIGN
	{"subdot", {'\u2abd', 0}, 1}, // SUBSET WITH DOT
	{"sube", {'\u2286', 0}, 1}, // SUBSET OF OR EQUAL TO
	{"subedot", {'\u2ac3', 0}, 1}, // SUBSET OF OR EQUAL TO WITH DOT ABOVE
	{"submult", {'\u2ac1', 0}, 1}, // SUBSET WITH MULTIPLICATION SIGN BELOW
	{"subnE", {'\u2acb', 0}, 1}, // SUBSET OF ABOVE NOT EQUAL TO
	{"subne", {'\u228a', 0}, 1}, // SUBSET OF WITH NOT EQUAL TO
	{"subplus", {'\u2abf', 0}, 1}, // SUBSET WITH PLUS SIGN BELOW
	{"subrarr", {'\u2979', 0}, 1}, // SUBSET ABOVE RIGHTWARDS ARROW
	{"subset", {'\u2282', 0}, 1}, // SUBSET OF
	{"subseteq", {'\u2286', 0}, 1}, // SUBSET OF OR EQUAL TO
	{"subseteqq", {'\u2ac5', 0}, 1}, // SUBSET OF ABOVE EQUALS SIGN
	{"subsetneq", {'\u228a', 0}, 1}, // SUBSET OF WITH NOT EQUAL TO
	{"subsetneqq", {'\u2acb', 0}, 1}, // SUBSET OF ABOVE NOT EQUAL TO
	{"subsim", {'\u2ac7', 0}, 1}, // SUBSET OF ABOVE TILDE OPERATOR
	{"subsub", {'\u2ad5', 0}, 1}, // SUBSET ABOVE SUBSET
	{"subsup", {'\u2ad3', 0}, 1}, // SUBSET ABOVE SUPERSET
	{"succ", {'\u227b', 0}, 1}, // SUCCEEDS
	{"succapprox", {'\u2ab8', 0}, 1}, // SUCCEEDS ABOVE ALMOST EQUAL TO
	{"succcurlyeq", {'\u227d', 0}, 1}, // SUCCEEDS OR EQUAL TO
	{"succeq", {'\u2ab0', 0}, 1}, // SUCCEEDS ABOVE SINGLE-LINE EQUALS SIGN
	{"succnapprox", {'\u2aba', 0}, 1}, // SUCCEEDS ABOVE NOT ALMOST EQUAL TO
	{"succneqq", {'\u2ab6', 0}, 1}, // SUCCEEDS ABOVE NOT EQUAL TO
	{"succnsim", {'\u22e9', 0}, 1}, // SUCCEEDS BUT NOT EQUIVALENT TO
	{"succsim", {'\u227f', 0}, 1}, // SUCCEEDS OR EQUIVALENT TO
	{"sum", {'\u2211', 0}, 1}, // N-ARY SUMMATION
	{"sumint", {'\u2a0b', 0}, 1}, // SUMMATION WITH INTEGRAL
	{"sung", {'\u266a', 0}, 1}, // EIGHTH NOTE
	{"sup", {'\u2283', 0}, 1}, // SUPERSET OF
	{"sup1", {'¹', 0}, 1}, // SUPERSCRIPT ONE
	{"sup2", {'²', 0}, 1}, // SUPERSCRIPT TWO
	{"sup3", {'³', 0}, 1}, // SUPERSCRIPT THREE
	{"supE", {'\u2ac6', 0}, 1}, // SUPERSET OF ABOVE EQUALS SIGN
	{"supdot", {'\u2abe', 0}, 1}, // SUPERSET WITH DOT
	{"supdsub", {'\u2ad8', 0}, 1}, // SUPERSET BESIDE AND JOINED BY DASH WITH SUBSET
	{"supe", {'\u2287', 0}, 1}, // SUPERSET OF OR EQUAL TO
	{"supedot", {'\u2ac4', 0}, 1}, // SUPERSET OF OR EQUAL TO WITH DOT ABOVE
	{"suphsol", {'\u27c9', 0}, 1}, // SUPERSET PRECEDING SOLIDUS
	{"suphsub", {'\u2ad7', 0}, 1}, // SUPERSET BESIDE SUBSET
	{"suplarr", {'\u297b', 0}, 1}, // SUPERSET ABOVE LEFTWARDS ARROW
	{"supmult", {'\u2ac2', 0}, 1}, // SUPERSET WITH MULTIPLICATION SIGN BELOW
	{"supnE", {'\u2acc', 0}, 1}, // SUPERSET OF ABOVE NOT EQUAL TO
	{"supne", {'\u228b', 0}, 1}, // SUPERSET OF WITH NOT EQUAL TO
	{"supplus", {'\u2ac0', 0}, 1}, // SUPERSET WITH PLUS SIGN BELOW
	{"supset", {'\u2283', 0}, 1}, // SUPERSET OF
	{"supseteq", {'\u2287', 0}, 1}, // SUPERSET OF OR EQUAL TO
	{"supseteqq", {'\u2ac6', 0}, 1}, // SUPERSET OF ABOVE EQUALS SIGN
	{"supsetneq", {'\u228b', 0}, 1}, // SUPERSET OF WITH NOT EQUAL TO
	{"supsetneqq", {'\u2acc', 0}, 1}, // SUPERSET OF ABOVE NOT EQUAL TO
	{"supsim", {'\u2ac8', 0}, 1}, // SUPERSET OF ABOVE TILDE OPERATOR
	{"supsub", {'\u2ad4', 0}, 1}, // SUPERSET ABOVE SUBSET
	{"supsup", {'\u2ad6', 0}, 1}, // SUPERSET ABOVE SUPERSET
	{"swArr", {'\u21d9', 0}, 1}, // SOUTH WEST DOUBLE ARROW
	{"swarhk", {'\u2926', 0}, 1}, // SOUTH WEST ARROW WITH HOOK
	{"swarr", {'\u2199', 0}, 1}, // SOUTH WEST ARROW
	{"swarrow", {'\u2199', 0}, 1}, // SOUTH WEST ARROW
	{"swnwar", {'\u292a', 0}, 1}, // SOUTH WEST ARROW AND NORTH WEST ARROW
	{"szlig", {'ß', 0}, 1}, // LATIN SMALL LETTER SHARP S
	{"target", {'\u2316', 0}, 1}, // POSITION INDICATOR
	{"tau", {'\u03c4', 0}, 1}, // GREEK SMALL LETTER TAU
	{"tbrk", {'\u23b4', 0}, 1}, // TOP SQUARE BRACKET
	{"tcaron", {'\u0165', 0}, 1}, // LATIN SMALL LETTER T WITH CARON
	{"tcedil", {'\u0163', 0}, 1}, // LATIN SMALL LETTER T WITH CEDILLA
	{"tcy", {'\u0442', 0}, 1}, // CYRILLIC SMALL LETTER TE
	{"tdot", {'\u20db', 0}, 1}, // COMBINING THREE DOTS ABOVE
	{"telrec", {'\u2315', 0}, 1}, // TELEPHONE RECORDER
	{"tfr", {'\U0001d531', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL T
	{"tgr", {'\u03c4', 0}, 1}, // GREEK SMALL LETTER TAU
	{"there4", {'\u2234', 0}, 1}, // THEREFORE
	{"therefore", {'\u2234', 0}, 1}, // THEREFORE
	{"thermod", {'\u29e7', 0}, 1}, // THERMODYNAMIC
	{"theta", {'\u03b8', 0}, 1}, // GREEK SMALL LETTER THETA
	{"thetas", {'\u03b8', 0}, 1}, // GREEK SMALL LETTER THETA
	{"thetasym", {'\u03d1', 0}, 1}, // GREEK THETA SYMBOL
	{"thetav", {'\u03d1', 0}, 1}, // GREEK THETA SYMBOL
	{"thgr", {'\u03b8', 0}, 1}, // GREEK SMALL LETTER THETA
	{"thickapprox", {'\u2248', 0}, 1}, // ALMOST EQUAL TO
	{"thicksim", {'\u223c', 0}, 1}, // TILDE OPERATOR
	{"thinsp", {'\u2009', 0}, 1}, // THIN SPACE
	{"thkap", {'\u2248', 0}, 1}, // ALMOST EQUAL TO
	{"thksim", {'\u223c', 0}, 1}, // TILDE OPERATOR
	{"thorn", {'þ', 0}, 1}, // LATIN SMALL LETTER THORN
	{"tilde", {'\u02dc', 0}, 1}, // SMALL TILDE
	{"timeint", {'\u2a18', 0}, 1}, // INTEGRAL WITH TIMES SIGN
	{"times", {'×', 0}, 1}, // MULTIPLICATION SIGN
	{"timesb", {'\u22a0', 0}, 1}, // SQUARED TIMES
	{"timesbar", {'\u2a31', 0}, 1}, // MULTIPLICATION SIGN WITH UNDERBAR
	{"timesd", {'\u2a30', 0}, 1}, // MULTIPLICATION SIGN WITH DOT ABOVE
	{"tint", {'\u222d', 0}, 1}, // TRIPLE INTEGRAL
	{"toea", {'\u2928', 0}, 1}, // NORTH EAST ARROW AND SOUTH EAST ARROW
	{"top", {'\u22a4', 0}, 1}, // DOWN TACK
	{"topbot", {'\u2336', 0}, 1}, // APL FUNCTIONAL SYMBOL I-BEAM
	{"topcir", {'\u2af1', 0}, 1}, // DOWN TACK WITH CIRCLE BELOW
	{"topf", {'\U0001d565', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL T
	{"topfork", {'\u2ada', 0}, 1}, // PITCHFORK WITH TEE TOP
	{"tosa", {'\u2929', 0}, 1}, // SOUTH EAST ARROW AND SOUTH WEST ARROW
	{"tprime", {'\u2034', 0}, 1}, // TRIPLE PRIME
	{"trade", {'\u2122', 0}, 1}, // TRADE MARK SIGN
	{"triS", {'\u29cc', 0}, 1}, // S IN TRIANGLE
	{"triangle", {'\u25b5', 0}, 1}, // WHITE UP-POINTING SMALL TRIANGLE
	{"triangledown", {'\u25bf', 0}, 1}, // WHITE DOWN-POINTING SMALL TRIANGLE
	{"triangleleft", {'\u25c3', 0}, 1}, // WHITE LEFT-POINTING SMALL TRIANGLE
	{"trianglelefteq", {'\u22b4', 0}, 1}, // NORMAL SUBGROUP OF OR EQUAL TO
	{"triangleq", {'\u225c', 0}, 1}, // DELTA EQUAL TO
	{"triangleright", {'\u25b9', 0}, 1}, // WHITE RIGHT-POINTING SMALL TRIANGLE
	{"trianglerighteq", {'\u22b5', 0}, 1}, // CONTAINS AS NORMAL SUBGROUP OR EQUAL TO
	{"tribar", {'\u29cb', 0}, 1}, // TRIANGLE WITH UNDERBAR
	{"tridot", {'\u25ec', 0}, 1}, // WHITE UP-POINTING TRIANGLE WITH DOT
	{"tridoto", {'\u29ca', 0}, 1}, // TRIANGLE WITH DOT ABOVE
	{"trie", {'\u225c', 0}, 1}, // DELTA EQUAL TO
	{"triminus", {'\u2a3a', 0}, 1}, // MINUS SIGN IN TRIANGLE
	{"triplus", {'\u2a39', 0}, 1}, // PLUS SIGN IN TRIANGLE
	{"trisb", {'\u29cd', 0}, 1}, // TRIANGLE WITH SERIFS AT BOTTOM
	{"tritime", {'\u2a3b', 0}, 1}, // MULTIPLICATION SIGN IN TRIANGLE
	{"trpezium", {'\u23e2', 0}, 1}, // WHITE TRAPEZIUM
	{"tscr", {'\U0001d4c9', 0}, 1}, // MATHEMATICAL SCRIPT SMALL T
	{"tscy", {'\u0446', 0}, 1}, // CYRILLIC SMALL LETTER TSE
	{"tshcy", {'\u045b', 0}, 1}, // CYRILLIC SMALL LETTER TSHE
	{"tstrok", {'\u0167', 0}, 1}, // LATIN SMALL LETTER T WITH STROKE
	{"tverbar", {'\u2980', 0}, 1}, // TRIPLE VERTICAL BAR DELIMITER
	{"twixt", {'\u226c', 0}, 1}, // BETWEEN
	{"twoheadleftarrow", {'\u219e', 0}, 1}, // LEFTWARDS TWO HEADED ARROW
	{"twoheadrightarrow", {'\u21a0', 0}, 1}, // RIGHTWARDS TWO HEADED ARROW
	{"uAarr", {'\u290a', 0}, 1}, // UPWARDS TRIPLE ARROW
	{"uArr", {'\u21d1', 0}, 1}, // UPWARDS DOUBLE ARROW
	{"uHar", {'\u2963', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFT BESIDE UPWARDS HARPOON WITH BARB RIGHT
	{"uacgr", {'\u03cd', 0}, 1}, // GREEK SMALL LETTER UPSILON WITH TONOS
	{"uacute", {'ú', 0}, 1}, // LATIN SMALL LETTER U WITH ACUTE
	{"uarr", {'\u2191', 0}, 1}, // UPWARDS ARROW
	{"uarr2", {'\u21c8', 0}, 1}, // UPWARDS PAIRED ARROWS
	{"uarrb", {'\u2912', 0}, 1}, // UPWARDS ARROW TO BAR
	{"uarrln", {'\u2909', 0}, 1}, // UPWARDS ARROW WITH HORIZONTAL STROKE
	{"ubrcy", {'\u045e', 0}, 1}, // CYRILLIC SMALL LETTER SHORT U
	{"ubreve", {'\u016d', 0}, 1}, // LATIN SMALL LETTER U WITH BREVE
	{"ucirc", {'û', 0}, 1}, // LATIN SMALL LETTER U WITH CIRCUMFLEX
	{"ucy", {'\u0443', 0}, 1}, // CYRILLIC SMALL LETTER U
	{"udarr", {'\u21c5', 0}, 1}, // UPWARDS ARROW LEFTWARDS OF DOWNWARDS ARROW
	{"udblac", {'\u0171', 0}, 1}, // LATIN SMALL LETTER U WITH DOUBLE ACUTE
	{"udhar", {'\u296e', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFT BESIDE DOWNWARDS HARPOON WITH BARB RIGHT
	{"udiagr", {'\u03b0', 0}, 1}, // GREEK SMALL LETTER UPSILON WITH DIALYTIKA AND TONOS
	{"udigr", {'\u03cb', 0}, 1}, // GREEK SMALL LETTER UPSILON WITH DIALYTIKA
	{"udrbrk", {'\u23b5', 0}, 1}, // BOTTOM SQUARE BRACKET
	{"udrcub", {'\u23df', 0}, 1}, // BOTTOM CURLY BRACKET
	{"udrpar", {'\u23dd', 0}, 1}, // BOTTOM PARENTHESIS
	{"ufisht", {'\u297e', 0}, 1}, // UP FISH TAIL
	{"ufr", {'\U0001d532', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL U
	{"ugr", {'\u03c5', 0}, 1}, // GREEK SMALL LETTER UPSILON
	{"ugrave", {'ù', 0}, 1}, // LATIN SMALL LETTER U WITH GRAVE
	{"uharl", {'\u21bf', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFTWARDS
	{"uharr", {'\u21be', 0}, 1}, // UPWARDS HARPOON WITH BARB RIGHTWARDS
	{"uhblk", {'\u2580', 0}, 1}, // UPPER HALF BLOCK
	{"ulcorn", {'\u231c', 0}, 1}, // TOP LEFT CORNER
	{"ulcorner", {'\u231c', 0}, 1}, // TOP LEFT CORNER
	{"ulcrop", {'\u230f', 0}, 1}, // TOP LEFT CROP
	{"uldlshar", {'\u2951', 0}, 1}, // UP BARB LEFT DOWN BARB LEFT HARPOON
	{"ulharb", {'\u2958', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFT TO BAR
	{"ultri", {'\u25f8', 0}, 1}, // UPPER LEFT TRIANGLE
	{"umacr", {'\u016b', 0}, 1}, // LATIN SMALL LETTER U WITH MACRON
	{"uml", {'¨', 0}, 1}, // DIAERESIS
	{"uogon", {'\u0173', 0}, 1}, // LATIN SMALL LETTER U WITH OGONEK
	{"uopf", {'\U0001d566', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL U
	{"uparrow", {'\u2191', 0}, 1}, // UPWARDS ARROW
	{"updownarrow", {'\u2195', 0}, 1}, // UP DOWN ARROW
	{"upharpoonleft", {'\u21bf', 0}, 1}, // UPWARDS HARPOON WITH BARB LEFTWARDS
	{"upharpoonright", {'\u21be', 0}, 1}, // UPWARDS HARPOON WITH BARB RIGHTWARDS
	{"upint", {'\u2a1b', 0}, 1}, // INTEGRAL WITH OVERBAR
	{"uplus", {'\u228e', 0}, 1}, // MULTISET UNION
	{"upsi", {'\u03c5', 0}, 1}, // GREEK SMALL LETTER UPSILON
	{"upsih", {'\u03d2', 0}, 1}, // GREEK UPSILON WITH HOOK SYMBOL
	{"upsilon", {'\u03c5', 0}, 1}, // GREEK SMALL LETTER UPSILON
	{"upuparrows", {'\u21c8', 0}, 1}, // UPWARDS PAIRED ARROWS
	{"urcorn", {'\u231d', 0}, 1}, // TOP RIGHT CORNER
	{"urcorner", {'\u231d', 0}, 1}, // TOP RIGHT CORNER
	{"urcrop", {'\u230e', 0}, 1}, // TOP RIGHT CROP
	{"urdrshar", {'\u294f', 0}, 1}, // UP BARB RIGHT DOWN BARB RIGHT HARPOON
	{"urharb", {'\u2954', 0}, 1}, // UPWARDS HARPOON WITH BARB RIGHT TO BAR
	{"uring", {'\u016f', 0}, 1}, // LATIN SMALL LETTER U WITH RING ABOVE
	{"urtri", {'\u25f9', 0}, 1}, // UPPER RIGHT TRIANGLE
	{"urtrif", {'\u25e5', 0}, 1}, // BLACK UPPER RIGHT TRIANGLE
	{"uscr", {'\U0001d4ca', 0}, 1}, // MATHEMATICAL SCRIPT SMALL U
	{"utdot", {'\u22f0', 0}, 1}, // UP RIGHT DIAGONAL ELLIPSIS
	{"utilde", {'\u0169', 0}, 1}, // LATIN SMALL LETTER U WITH TILDE
	{"utri", {'\u25b5', 0}, 1}, // WHITE UP-POINTING SMALL TRIANGLE
	{"utrif", {'\u25b4', 0}, 1}, // BLACK UP-POINTING SMALL TRIANGLE
	{"uuarr", {'\u21c8', 0}, 1}, // UPWARDS PAIRED ARROWS
	{"uuml", {'ü', 0}, 1}, // LATIN SMALL LETTER U WITH DIAERESIS
	{"uwangle", {'\u29a7', 0}, 1}, // OBLIQUE ANGLE OPENING DOWN
	{"vArr", {'\u21d5', 0}, 1}, // UP DOWN DOUBLE ARROW
	{"vBar", {'\u2ae8', 0}, 1}, // SHORT UP TACK WITH UNDERBAR
	{"vBarv", {'\u2ae9', 0}, 1}, // SHORT UP TACK ABOVE SHORT DOWN TACK
	{"vDash", {'\u22a8', 0}, 1}, // TRUE
	{"vDdash", {'\u2ae2', 0}, 1}, // VERTICAL BAR TRIPLE RIGHT TURNSTILE
	{"vangrt", {'\u299c', 0}, 1}, // RIGHT ANGLE VARIANT WITH SQUARE
	{"varepsilon", {'\u03f5', 0}, 1}, // GREEK LUNATE EPSILON SYMBOL
	{"varkappa", {'\u03f0', 0}, 1}, // GREEK KAPPA SYMBOL
	{"varnothing", {'\u2205', 0}, 1}, // EMPTY SET
	{"varphi", {'\u03d5', 0}, 1}, // GREEK PHI SYMBOL
	{"varpi", {'\u03d6', 0}, 1}, // GREEK PI SYMBOL
	{"varpropto", {'\u221d', 0}, 1}, // PROPORTIONAL TO
	{"varr", {'\u2195', 0}, 1}, // UP DOWN ARROW
	{"varrho", {'\u03f1', 0}, 1}, // GREEK RHO SYMBOL
	{"varsigma", {'\u03c2', 0}, 1}, // GREEK SMALL LETTER FINAL SIGMA
	{"varsubsetneq", {'\u228a', '\ufe00'}, 2}, // SUBSET OF WITH NOT EQUAL TO - variant with stroke through bottom members
	{"varsubsetneqq", {'\u2acb', '\ufe00'}, 2}, // SUBSET OF ABOVE NOT EQUAL TO - variant with stroke through bottom members
	{"varsupsetneq", {'\u228b', '\ufe00'}, 2}, // SUPERSET OF WITH NOT EQUAL TO - variant with stroke through bottom members
	{"varsupsetneqq", {'\u2acc', '\ufe00'}, 2}, // SUPERSET OF ABOVE NOT EQUAL TO - variant with stroke through bottom members
	{"vartheta", {'\u03d1', 0}, 1}, // GREEK THETA SYMBOL
	{"vartriangleleft", {'\u22b2', 0}, 1}, // NORMAL SUBGROUP OF
	{"vartriangleright", {'\u22b3', 0}, 1}, // CONTAINS AS NORMAL SUBGROUP
	{"vbrtri", {'\u29d0', 0}, 1}, // VERTICAL BAR BESIDE RIGHT TRIANGLE
	{"vcy", {'\u0432', 0}, 1}, // CYRILLIC SMALL LETTER VE
	{"vdash", {'\u22a2', 0}, 1}, // RIGHT TACK
	{"vee", {'\u2228', 0}, 1}, // LOGICAL OR
	{"veeBar", {'\u2a63', 0}, 1}, // LOGICAL OR WITH DOUBLE UNDERBAR
	{"veebar", {'\u22bb', 0}, 1}, // XOR
	{"veeeq", {'\u225a', 0}, 1}, // EQUIANGULAR TO
	{"vellip", {'\u22ee', 0}, 1}, // VERTICAL ELLIPSIS
	{"vellip4", {'\u2999', 0}, 1}, // DOTTED FENCE
	{"vellipv", {'\u2af6', 0}, 1}, // TRIPLE COLON OPERATOR
	{"verbar", {'|', 0}, 1}, // VERTICAL LINE
	{"vert", {'|', 0}, 1}, // VERTICAL LINE
	{"vert3", {'\u2af4', 0}, 1}, // TRIPLE VERTICAL BAR BINARY RELATION
	{"vfr", {'\U0001d533', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL V
	{"vldash", {'\u23a3', 0}, 1}, // LEFT SQUARE BRACKET LOWER CORNER
	{"vltri", {'\u22b2', 0}, 1}, // NORMAL SUBGROUP OF
	{"vnsub", {'\u2282', '\u20d2'}, 2}, // SUBSET OF with vertical line
	{"vnsup", {'\u2283', '\u20d2'}, 2}, // SUPERSET OF with vertical line
	{"vopf", {'\U0001d567', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL V
	{"vprime", {'\u2032', 0}, 1}, // PRIME
	{"vprop", {'\u221d', 0}, 1}, // PROPORTIONAL TO
	{"vrtri", {'\u22b3', 0}, 1}, // CONTAINS AS NORMAL SUBGROUP
	{"vscr", {'\U0001d4cb', 0}, 1}, // MATHEMATICAL SCRIPT SMALL V
	{"vsubnE", {'\u2acb', '\ufe00'}, 2}, // SUBSET OF ABOVE NOT EQUAL TO - variant with stroke through bottom members
	{"vsubne", {'\u228a', '\ufe00'}, 2}, // SUBSET OF WITH NOT EQUAL TO - variant with stroke through bottom members
	{"vsupnE", {'\u2acc', '\ufe00'}, 2}, // SUPERSET OF ABOVE NOT EQUAL TO - variant with stroke through bottom members
	{"vsupne", {'\u228b', '\ufe00'}, 2}, // SUPERSET OF WITH NOT EQUAL TO - variant with stroke through bottom members
	{"vzigzag", {'\u299a', 0}, 1}, // VERTICAL ZIGZAG LINE
	{"wcirc", {'\u0175', 0}, 1}, // LATIN SMALL LETTER W WITH CIRCUMFLEX
	{"wedbar", {'\u2a5f', 0}, 1}, // LOGICAL AND WITH UNDERBAR
	{"wedge", {'\u2227', 0}, 1}, // LOGICAL AND
	{"wedgeq", {'\u2259', 0}, 1}, // ESTIMATES
	{"weierp", {'\u2118', 0}, 1}, // SCRIPT CAPITAL P
	{"wfr", {'\U0001d534', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL W
	{"wopf", {'\U0001d568', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL W
	{"wp", {'\u2118', 0}, 1}, // SCRIPT CAPITAL P
	{"wr", {'\u2240', 0}, 1}, // WREATH PRODUCT
	{"wreath", {'\u2240', 0}, 1}, // WREATH PRODUCT
	{"wscr", {'\U0001d4cc', 0}, 1}, // MATHEMATICAL SCRIPT SMALL W
	{"xandand", {'\u2a07', 0}, 1}, // TWO LOGICAL AND OPERATOR
	{"xbsol", {'\u2571', 0}, 1}, // BOX DRAWINGS LIGHT DIAGONAL UPPER RIGHT TO LOWER LEFT
	{"xcap", {'\u22c2', 0}, 1}, // N-ARY INTERSECTION
	{"xcirc", {'\u25ef', 0}, 1}, // LARGE CIRCLE
	{"xcup", {'\u22c3', 0}, 1}, // N-ARY UNION
	{"xcupdot", {'\u2a03', 0}, 1}, // N-ARY UNION OPERATOR WITH DOT
	{"xdtri", {'\u25bd', 0}, 1}, // WHITE DOWN-POINTING TRIANGLE
	{"xfr", {'\U0001d535', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL X
	{"xgr", {'\u03be', 0}, 1}, // GREEK SMALL LETTER XI
	{"xhArr", {'\u27fa', 0}, 1}, // LONG LEFT RIGHT DOUBLE ARROW
	{"xharr", {'\u27f7', 0}, 1}, // LONG LEFT RIGHT ARROW
	{"xi", {'\u03be', 0}, 1}, // GREEK SMALL LETTER XI
	{"xlArr", {'\u27f8', 0}, 1}, // LONG LEFTWARDS DOUBLE ARROW
	{"xlarr", {'\u27f5', 0}, 1}, // LONG LEFTWARDS ARROW
	{"xmap", {'\u27fc', 0}, 1}, // LONG RIGHTWARDS ARROW FROM BAR
	{"xnis", {'\u22fb', 0}, 1}, // CONTAINS WITH VERTICAL BAR AT END OF HORIZONTAL STROKE
	{"xodot", {'\u2a00', 0}, 1}, // N-ARY CIRCLED DOT OPERATOR
	{"xopf", {'\U0001d569', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL X
	{"xoplus", {'\u2a01', 0}, 1}, // N-ARY CIRCLED PLUS OPERATOR
	{"xoror", {'\u2a08', 0}, 1}, // TWO LOGICAL OR OPERATOR
	{"xotime", {'\u2a02', 0}, 1}, // N-ARY CIRCLED TIMES OPERATOR
	{"xrArr", {'\u27f9', 0}, 1}, // LONG RIGHTWARDS DOUBLE ARROW
	{"xrarr", {'\u27f6', 0}, 1}, // LONG RIGHTWARDS ARROW
	{"xscr", {'\U0001d4cd', 0}, 1}, // MATHEMATICAL SCRIPT SMALL X
	{"xsol", {'\u2572', 0}, 1}, // BOX DRAWINGS LIGHT DIAGONAL UPPER LEFT TO LOWER RIGHT
	{"xsqcap", {'\u2a05', 0}, 1}, // N-ARY SQUARE INTERSECTION OPERATOR
	{"xsqcup", {'\u2a06', 0}, 1}, // N-ARY SQUARE UNION OPERATOR
	{"xsqu", {'\u25fb', 0}, 1}, // WHITE MEDIUM SQUARE
	{"xsquf", {'\u25fc', 0}, 1}, // BLACK MEDIUM SQUARE
	{"xtimes", {'\u2a09', 0}, 1}, // N-ARY TIMES OPERATOR
	{"xuplus", {'\u2a04', 0}, 1}, // N-ARY UNION OPERATOR WITH PLUS
	{"xutri", {'\u25b3', 0}, 1}, // WHITE UP-POINTING TRIANGLE
	{"xvee", {'\u22c1', 0}, 1}, // N-ARY LOGICAL OR
	{"xwedge", {'\u22c0', 0}, 1}, // N-ARY LOGICAL AND
	{"yacute", {'ý', 0}, 1}, // LATIN SMALL LETTER Y WITH ACUTE
	{"yacy", {'\u044f', 0}, 1}, // CYRILLIC SMALL LETTER YA
	{"ycirc", {'\u0177', 0}, 1}, // LATIN SMALL LETTER Y WITH CIRCUMFLEX
	{"ycy", {'\u044b', 0}, 1}, // CYRILLIC SMALL LETTER YERU
	{"yen", {'¥', 0}, 1}, // YEN SIGN
	{"yfr", {'\U0001d536', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL Y
	{"yicy", {'\u0457', 0}, 1}, // CYRILLIC SMALL LETTER YI
	{"yopf", {'\U0001d56a', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL Y
	{"yscr", {'\U0001d4ce', 0}, 1}, // MATHEMATICAL SCRIPT SMALL Y
	{"yucy", {'\u044e', 0}, 1}, // CYRILLIC SMALL LETTER YU
	{"yuml", {'ÿ', 0}, 1}, // LATIN SMALL LETTER Y WITH DIAERESIS
	{"zacute", {'\u017a', 0}, 1}, // LATIN SMALL LETTER Z WITH ACUTE
	{"zcaron", {'\u017e', 0}, 1}, // LATIN SMALL LETTER Z WITH CARON
	{"zcy", {'\u0437', 0}, 1}, // CYRILLIC SMALL LETTER ZE
	{"zdot", {'\u017c', 0}, 1}, // LATIN SMALL LETTER Z WITH DOT ABOVE
	{"zeetrf", {'\u2128', 0}, 1}, // BLACK-LETTER CAPITAL Z
	{"zeta", {'\u03b6', 0}, 1}, // GREEK SMALL LETTER ZETA
	{"zfr", {'\U0001d537', 0}, 1}, // MATHEMATICAL FRAKTUR SMALL Z
	{"zgr", {'\u03b6', 0}, 1}, // GREEK SMALL LETTER ZETA
	{"zhcy", {'\u0436', 0}, 1}, // CYRILLIC SMALL LETTER ZHE
	{"zigrarr", {'\u21dd', 0}, 1}, // RIGHTWARDS SQUIGGLE ARROW
	{"zopf", {'\U0001d56b', 0}, 1}, // MATHEMATICAL DOUBLE-STRUCK SMALL Z
	{"zscr", {'\U0001d4cf', 0}, 1}, // MATHEMATICAL SCRIPT SMALL Z
	{"zwj", {'\u200d', 0}, 1}, // ZERO WIDTH JOINER
	{"zwnj", {'\u200c', 0}, 1}, // ZERO WIDTH NON-JOINER
}


/*
	Input:
		entity_name - a string, like "copy" that describes a user-encoded Unicode entity as used in XML.

	Returns:
		"decoded"    - The decoded runes if found by name, or all zero otherwise.
		"rune_count" - The number of decoded runes
		"ok"         - true if found, false if not.

	IMPORTANT: XML processors (including browsers) treat these names as case-sensitive. So do we.
*/
named_xml_entity_to_rune :: proc(name: string) -> (decoded: [2]rune, rune_count: int, ok: bool) {
	/*
		Early out if the name is too short or too long.
		min as a precaution in case the generated table has a bogus value.
	*/
	if len(name) < min(1, XML_NAME_TO_RUNE_MIN_LENGTH) || len(name) > XML_NAME_TO_RUNE_MAX_LENGTH {
		return
	}

	low, high := 0, len(xml_entity_entries)
	for low < high {
		middle := low + (high - low) / 2
		if xml_entity_entries[middle].name < name {
			low = middle + 1
		} else {
			high = middle
		}
	}
	if low < len(xml_entity_entries) && xml_entity_entries[low].name == name {
		entry := xml_entity_entries[low]
		return entry.decoded, entry.rune_count, true
	}
	return
}

@(private)
HTML5_LEGACY_NAME_MAX_LENGTH :: 6

@(private)
is_html5_legacy_entity_name :: proc(name: string) -> bool {
	switch name {
	case "AElig", "AMP", "Aacute", "Acirc", "Agrave", "Aring", "Atilde", "Auml",
		"COPY", "Ccedil", "ETH", "Eacute", "Ecirc", "Egrave", "Euml", "GT",
		"Iacute", "Icirc", "Igrave", "Iuml", "LT", "Ntilde", "Oacute", "Ocirc",
		"Ograve", "Oslash", "Otilde", "Ouml", "QUOT", "REG", "THORN", "Uacute",
		"Ucirc", "Ugrave", "Uuml", "Yacute", "aacute", "acirc", "acute", "aelig",
		"agrave", "amp", "aring", "atilde", "auml", "brvbar", "ccedil", "cedil",
		"cent", "copy", "curren", "deg", "divide", "eacute", "ecirc", "egrave",
		"eth", "euml", "frac12", "frac14", "frac34", "gt", "iacute", "icirc",
		"iexcl", "igrave", "iquest", "iuml", "laquo", "lt", "macr", "micro",
		"middot", "nbsp", "not", "ntilde", "oacute", "ocirc", "ograve", "ordf",
		"ordm", "oslash", "otilde", "ouml", "para", "plusmn", "pound", "quot",
		"raquo", "reg", "sect", "shy", "sup1", "sup2", "sup3", "szlig",
		"thorn", "times", "uacute", "ucirc", "ugrave", "uml", "uuml", "yacute",
		"yen", "yuml":
		return true
	}
	return false
}

@(private)
is_non_html5_entity_name :: proc(name: string) -> bool {
	switch name {
	case "Aacgr", "Agr", "Ast", "Barint", "Barwedl", "Bgr", "Bvert", "Dgr",
		"EEacgr", "EEgr", "Eacgr", "Egr", "Game", "Ggr", "Iacgr", "Idigr",
		"Igr", "KHgr", "Kgr", "Lgr", "Ltbar", "Mapfrom", "Mapto", "Mgr",
		"Ngr", "OHacgr", "OHgr", "Oacgr", "Ogr", "PHgr", "PSgr", "Pgr",
		"Rgr", "Sgr", "THgr", "Tgr", "Thetav", "Uacgr", "Udigr", "Ugr",
		"Xgr", "Zgr", "aacgr", "actuary", "agr", "ang90", "angdnl", "angdnr",
		"angles", "angupl", "arrllsr", "arrlrsl", "arrsrll", "astb", "b.Delta", "b.Gamma",
		"b.Gammad", "b.Lambda", "b.Omega", "b.Phi", "b.Pi", "b.Psi", "b.Sigma", "b.Theta",
		"b.Upsi", "b.Xi", "b.alpha", "b.beta", "b.chi", "b.delta", "b.epsi", "b.epsiv",
		"b.eta", "b.gamma", "b.gammad", "b.iota", "b.kappa", "b.kappav", "b.lambda", "b.mu",
		"b.nu", "b.omega", "b.phi", "b.phiv", "b.pi", "b.piv", "b.psi", "b.rho",
		"b.rhov", "b.sigma", "b.sigmav", "b.tau", "b.thetas", "b.thetav", "b.upsi", "b.xi",
		"b.zeta", "barV", "bdlhar", "bdrhar", "bgr", "bldhar", "bluhar", "brdhar",
		"bruhar", "btimes", "bulhar", "burhar", "capint", "cirb", "cirdarr", "cirerr",
		"cirfdarr", "cirferr", "closur", "cupint", "cupre", "dAarr", "dalembrt", "darr2",
		"darrb", "darrln", "dashV", "dgr", "diamdarr", "diamerr", "diamerrf", "dlarr",
		"dlharb", "drarr", "drharb", "dtrilf", "dtrirf", "dumap", "eacgr", "eeacgr",
		"eegr", "egr", "epsis", "eqeq", "fbowtie", "fdiag", "fdiordi", "fdonearr",
		"fhrglass", "gcedil", "ggr", "gsdot", "gtrpar", "hrglass", "htimes", "iacgr",
		"idiagr", "idigr", "igr", "iprodr", "isinvb", "jnodot", "kgr", "khgr",
		"koppa", "larr2", "ldharb", "ldot", "ldrdshar", "lfbowtie", "lftimes", "lgr",
		"lltrif", "locub", "lowint", "lpargt", "lrarr2", "lrhar2", "ltrivb", "luharb",
		"lurushar", "mgr", "neonwarr", "neosearr", "neswsarr", "ngr", "nltrivb", "nprsim",
		"nsGt", "nsLt", "nscsim", "nsqsub", "nsqsup", "nvbrtri", "nwonearr", "nwsesarr",
		"oacgr", "obsol", "ogr", "ohacgr", "ohgr", "opfgamma", "opfpi", "opfsum",
		"ovrbrk", "ovrcub", "ovrpar", "oxuarr", "pgr", "phgr", "phis", "plustrif",
		"psgr", "rarr2", "rarr3", "rarrx", "rdharb", "rdiag", "rdiofdi", "rdosearr",
		"rfbowtie", "rftimes", "rgr", "rimply", "rlarr2", "rlhar2", "rocub", "rsolbar",
		"ruharb", "samalg", "sampi", "sbsol", "seonearr", "sfgr", "sgr", "shuffle",
		"slint", "squb", "squerr", "squferr", "stigma", "sumint", "tgr", "thermod",
		"thetas", "thgr", "timeint", "triS", "tribar", "tridoto", "tverbar", "uAarr",
		"uacgr", "uarr2", "uarrb", "uarrln", "udiagr", "udigr", "udrbrk", "udrcub",
		"udrpar", "ugr", "uldlshar", "ulharb", "upint", "urdrshar", "urharb", "urtrif",
		"vDdash", "vbrtri", "veeBar", "vellip4", "vellipv", "vert3", "vldash", "vprime",
		"xandand", "xbsol", "xcupdot", "xgr", "xoror", "xsol", "xsqcap", "xsqu",
		"xsquf", "xtimes", "zgr":
		return true
	}
	return false
}

/*
	------ GENERATED ------ DO NOT EDIT ------ GENERATED ------ DO NOT EDIT ------ GENERATED ------
*/

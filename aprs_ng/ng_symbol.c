/* Codes as in www.aprs.org/symbols/symbolsX.txt; the names are ours, 15 characters at most. In the order of the names, a line each:
 * its table, its code, its name. In one text, as fields of a fixed size take a third more. */
#include "ng_symbol.h"

static const char SYMBOLS[] =
	"\\<ADVISORY\n/AAID STATION\n/^AIRCRAFT\n\\^AIRCRAFT\n/aAMBULANCE\n\\lAREA\n\\aARES\n/VATV\n/OBALLOON\n\\$BANK\n"
	"/BBBS\n/uBIG TRUCK\n/bBIKE\n/sBOAT\n\\sBOAT\n\\ABOX\n/,BOY SCOUTS\n\\NBUOY\n/UBUS\n/;CAMPING\n/CCANOE\n/>CAR\n"
	"\\>CAR\n\\+CHURCH\n\\0CIRCLE\n\\cCIVIL DEFENSE\n\\(CLOUDY\n\\CCOAST GUARD\n/cCOMMAND POST\n\\'CRASH SITE\n"
	"\\DDEPOT\n/\\DF STATION\n/#DIGIPEATER\n\\#DIGIPEATER\n/`DISH ANTENNA\n/pDOG\n/%DX CLUSTER\n\\dDX SPOT\n"
	"\\QEARTHQUAKE\n\\!EMERGENCY\n/oEMERGENCY OPS\n/EEYEBALL\n/?FILE SERVER\n/:FIRE\n/dFIRE STATION\n/fFIRE TRUCK\n"
	"\\)FIRENET\n\\wFLOOD\n\\fFUNNEL CLOUD\n\\gGALE FLAGS\n\\9GAS STATION\n\\&GATEWAY\n\\,GIRL SCOUTS\n/gGLIDER\n"
	"/GGRID SQUARE\n/qGRID SQUARE 2\n\\HHAZE\n/XHELICOPTER\n/&HF GATEWAY\n/eHORSE\n/hHOSPITAL\n/HHOTEL\n/-HOUSE\n"
	"\\-HOUSE\n\\@HURRICANE\n/@HURRICANE PATH\n\\?INFO KIOSK\n/iISLAND\n/jJEEP\n\\KKENWOOD HT\n/lLAPTOP\n"
	"\\LLIGHTHOUSE\n/MMAC USER\n\\MMARS\n/mMIC-E REPEATER\n/<MOTORCYCLE\n/RMOTORHOME\n\\8NETWORK NODE\n/nNODE\n"
	"/NNTS STATION\n\\;PARK\n\\PPARKING\n/LPC USER\n\\XPHARMACY\n/$PHONE\n\\iPOI\n/PPOLICE\n/!POLICE STATION\n"
	"/]POST OFFICE\n\\%POWER PLANT\n\\YRADIO\n\\`RAIN\n\\IRAIN SHOWER\n/+RED CROSS\n//RED DOT\n/rREPEATER\n"
	"\\RRESTAURANT\n\\rRESTROOMS\n\\OROCKET\n/YSAILBOAT\n\\SSATELLITE\n/(SATELLITE STN\n/KSCHOOL\n\\zSHELTER\n"
	"\\ySKYWARN\n\\eSLEET\n/'SMALL AIRCRAFT\n\\oSMALL CIRCLE\n\\ESMOKE\n/*SNOWMOBILE\n/SSPACE SHUTTLE\n/TSSTV\n"
	"\\hSTORE\n\\USUNNY\n\\kSUV\n/ITCP/IP\n\\TTHUNDERSTORM\n\\tTORNADO\n/FTRACTOR\n/=TRAIN\n\\nTRIANGLE\n/kTRUCK\n"
	"\\uTRUCK\n/tTRUCK STOP\n/xUNIX\n\\.UNKNOWN PLACE\n\\mVALUE SIGN\n/vVAN\n\\vVAN\n\\VVORTAC\n/[WALKING\n"
	"\\[WALL CLOUD\n/wWATER STATION\n\\/WAYPOINT\n/WWEATHER OFFICE\n\\WWEATHER OFFICE\n/_WEATHER STATION\n"
	"\\_WEATHER STATION\n/)WHEELCHAIR\n/ZWINDOWS PC\n\\jWORK ZONE\n\\xWRECK\n/.X MARK\n/yYAGI AT HOME\n";

const char *sy_get(unsigned at, char *name)
{
	const char *s = SYMBOLS;
	unsigned n;

	while (at)
		at -= *s++ == '\n';
	if (name) {
		for (n = 0; s[n + 2u] != '\n'; n++)
			name[n] = s[n + 2u];
		name[n] = 0;
	}
	return s;
}

int sy_find(char table, char code)
{
	const char *s = SYMBOLS;

	if (table != '/')
		table = '\\';
	for (int i = 0; *s; i++) {
		if (s[0] == table && s[1] == code)
			return i;
		while (*s++ != '\n')
			;
	}
	return -1;
}

unsigned sy_letter(unsigned at, unsigned digit)
{
	static const char FIRST[] = "ADGJMPTW[";     /* of the keys 2 to 9; [ comes after Z */
	char lo, hi, c;

	if (digit < 2u || digit > 9u || at >= SY_COUNT)
		return at;
	lo = FIRST[digit - 2u];
	hi = FIRST[digit - 1u];
	c = sy_get(at, 0)[2];
	c = c >= lo && c < hi - 1 ? (char)(c + 1) : lo;
	for (unsigned round = 0; round < 2u; round++, c = lo)
		for (unsigned i = 0; i < SY_COUNT; i++) {
			char f = sy_get(i, 0)[2];

			if (f >= c && f < hi)
				return i;
		}
	return at;
}

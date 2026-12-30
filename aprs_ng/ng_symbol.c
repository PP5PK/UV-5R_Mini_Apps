/* Codes as in www.aprs.org/symbols/symbolsX.txt; the names are ours, 15 characters at most. */
#include "ng_symbol.h"

const Symbol SYMBOLS[] = {
	{ '\\', '<', "ADVISORY" }, { '/', 'A', "AID STATION" }, { '/', '^', "AIRCRAFT" }, { '\\', '^', "AIRCRAFT" },
	{ '/', 'a', "AMBULANCE" }, { '\\', 'l', "AREA" }, { '\\', 'a', "ARES" }, { '/', 'V', "ATV" }, { '/', 'O', "BALLOON" },
	{ '\\', '$', "BANK" }, { '/', 'B', "BBS" }, { '/', 'u', "BIG TRUCK" }, { '/', 'b', "BIKE" }, { '/', 's', "BOAT" },
	{ '\\', 's', "BOAT" }, { '\\', 'A', "BOX" }, { '/', ',', "BOY SCOUTS" }, { '\\', 'N', "BUOY" }, { '/', 'U', "BUS" },
	{ '/', ';', "CAMPING" }, { '/', 'C', "CANOE" }, { '/', '>', "CAR" }, { '\\', '>', "CAR" }, { '\\', '+', "CHURCH" },
	{ '\\', '0', "CIRCLE" }, { '\\', 'c', "CIVIL DEFENSE" }, { '\\', '(', "CLOUDY" }, { '\\', 'C', "COAST GUARD" },
	{ '/', 'c', "COMMAND POST" }, { '\\', '\'', "CRASH SITE" }, { '\\', 'D', "DEPOT" }, { '/', '\\', "DF STATION" },
	{ '/', '#', "DIGIPEATER" }, { '\\', '#', "DIGIPEATER" }, { '/', '`', "DISH ANTENNA" }, { '/', 'p', "DOG" },
	{ '/', '%', "DX CLUSTER" }, { '\\', 'd', "DX SPOT" }, { '\\', 'Q', "EARTHQUAKE" }, { '\\', '!', "EMERGENCY" },
	{ '/', 'o', "EMERGENCY OPS" }, { '/', 'E', "EYEBALL" }, { '/', '?', "FILE SERVER" }, { '/', ':', "FIRE" },
	{ '/', 'd', "FIRE STATION" }, { '/', 'f', "FIRE TRUCK" }, { '\\', ')', "FIRENET" }, { '\\', 'w', "FLOOD" },
	{ '\\', 'f', "FUNNEL CLOUD" }, { '\\', 'g', "GALE FLAGS" }, { '\\', '9', "GAS STATION" }, { '\\', '&', "GATEWAY" },
	{ '\\', ',', "GIRL SCOUTS" }, { '/', 'g', "GLIDER" }, { '/', 'G', "GRID SQUARE" }, { '/', 'q', "GRID SQUARE 2" },
	{ '\\', 'H', "HAZE" }, { '/', 'X', "HELICOPTER" }, { '/', '&', "HF GATEWAY" }, { '/', 'e', "HORSE" }, { '/', 'h', "HOSPITAL" },
	{ '/', 'H', "HOTEL" }, { '/', '-', "HOUSE" }, { '\\', '-', "HOUSE" }, { '\\', '@', "HURRICANE" },
	{ '/', '@', "HURRICANE PATH" }, { '\\', '?', "INFO KIOSK" }, { '/', 'i', "ISLAND" }, { '/', 'j', "JEEP" },
	{ '\\', 'K', "KENWOOD HT" }, { '/', 'l', "LAPTOP" }, { '\\', 'L', "LIGHTHOUSE" }, { '/', 'M', "MAC USER" },
	{ '\\', 'M', "MARS" }, { '/', 'm', "MIC-E REPEATER" }, { '/', '<', "MOTORCYCLE" }, { '/', 'R', "MOTORHOME" },
	{ '\\', '8', "NETWORK NODE" }, { '/', 'n', "NODE" }, { '/', 'N', "NTS STATION" }, { '\\', ';', "PARK" },
	{ '\\', 'P', "PARKING" }, { '/', 'L', "PC USER" }, { '\\', 'X', "PHARMACY" }, { '/', '$', "PHONE" }, { '\\', 'i', "POI" },
	{ '/', 'P', "POLICE" }, { '/', '!', "POLICE STATION" }, { '/', ']', "POST OFFICE" }, { '\\', '%', "POWER PLANT" },
	{ '\\', 'Y', "RADIO" }, { '\\', '`', "RAIN" }, { '\\', 'I', "RAIN SHOWER" }, { '/', '+', "RED CROSS" }, { '/', '/', "RED DOT" },
	{ '/', 'r', "REPEATER" }, { '\\', 'R', "RESTAURANT" }, { '\\', 'r', "RESTROOMS" }, { '\\', 'O', "ROCKET" },
	{ '/', 'Y', "SAILBOAT" }, { '\\', 'S', "SATELLITE" }, { '/', '(', "SATELLITE STN" }, { '/', 'K', "SCHOOL" },
	{ '\\', 'z', "SHELTER" }, { '\\', 'y', "SKYWARN" }, { '\\', 'e', "SLEET" }, { '/', '\'', "SMALL AIRCRAFT" },
	{ '\\', 'o', "SMALL CIRCLE" }, { '\\', 'E', "SMOKE" }, { '/', '*', "SNOWMOBILE" }, { '/', 'S', "SPACE SHUTTLE" },
	{ '/', 'T', "SSTV" }, { '\\', 'h', "STORE" }, { '\\', 'U', "SUNNY" }, { '\\', 'k', "SUV" }, { '/', 'I', "TCP/IP" },
	{ '\\', 'T', "THUNDERSTORM" }, { '\\', 't', "TORNADO" }, { '/', 'F', "TRACTOR" }, { '/', '=', "TRAIN" },
	{ '\\', 'n', "TRIANGLE" }, { '/', 'k', "TRUCK" }, { '\\', 'u', "TRUCK" }, { '/', 't', "TRUCK STOP" }, { '/', 'x', "UNIX" },
	{ '\\', '.', "UNKNOWN PLACE" }, { '\\', 'm', "VALUE SIGN" }, { '/', 'v', "VAN" }, { '\\', 'v', "VAN" }, { '\\', 'V', "VORTAC" },
	{ '/', '[', "WALKING" }, { '\\', '[', "WALL CLOUD" }, { '/', 'w', "WATER STATION" }, { '\\', '/', "WAYPOINT" },
	{ '/', 'W', "WEATHER OFFICE" }, { '\\', 'W', "WEATHER OFFICE" }, { '/', '_', "WEATHER STATION" },
	{ '\\', '_', "WEATHER STATION" }, { '/', ')', "WHEELCHAIR" }, { '/', 'Z', "WINDOWS PC" }, { '\\', 'j', "WORK ZONE" },
	{ '\\', 'x', "WRECK" }, { '/', '.', "X MARK" }, { '/', 'y', "YAGI AT HOME" },
};
const unsigned SYMBOL_COUNT = sizeof SYMBOLS / sizeof SYMBOLS[0];

int sy_find(char table, char code)
{
	if (table != '/')
		table = '\\';
	for (unsigned i = 0; i < SYMBOL_COUNT; i++)
		if (SYMBOLS[i].table == table && SYMBOLS[i].code == code)
			return (int)i;
	return -1;
}

unsigned sy_letter(unsigned at, unsigned digit)
{
	static const char FIRST[] = "ADGJMPTW[";     /* of the keys 2 to 9; [ comes after Z */
	char lo, hi, c;

	if (digit < 2u || digit > 9u || at >= SYMBOL_COUNT)
		return at;
	lo = FIRST[digit - 2u];
	hi = FIRST[digit - 1u];
	c = SYMBOLS[at].name[0];
	c = c >= lo && c < hi - 1 ? (char)(c + 1) : lo;
	for (unsigned round = 0; round < 2u; round++, c = lo)
		for (unsigned i = 0; i < SYMBOL_COUNT; i++)
			if (SYMBOLS[i].name[0] >= c && SYMBOLS[i].name[0] < hi)
				return i;
	return at;
}

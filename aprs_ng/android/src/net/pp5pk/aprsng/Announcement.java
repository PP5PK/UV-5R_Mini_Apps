package net.pp5pk.aprsng;

import java.nio.charset.StandardCharsets;

/** What the radio reads, after the companies 0xFFFF and 0xFFFE: see ng_phone.h. */
final class Announcement {
	static final int COMPANY = 0xFFFF, COMPANY_TIME = 0xFFFE;
	private static final int NONE = 255;

	private Announcement() { }

	/** "pp5abc-7" to "PP5ABC"; null if it is not a callsign. */
	static String call(String typed) {
		String c = typed.trim().toUpperCase(java.util.Locale.ROOT);
		int dash = c.indexOf('-');

		if (dash >= 0)
			c = c.substring(0, dash);
		return c.matches("(?=.*[0-9])(?=.*[A-Z])[A-Z0-9]{3,6}") ? c : null;
	}

	static byte[] of(String call, double lat, double lon, long ageMs) {
		byte[] c = call.getBytes(StandardCharsets.US_ASCII), b = new byte[12 + c.length];
		long age = Math.max(0, ageMs) / 4000;

		b[0] = 'N';
		b[1] = 'G';
		b[2] = 1;
		b[3] = (byte) Math.min(age, NONE);
		put(b, 4, (int) Math.round(lat * 100000));
		put(b, 8, (int) Math.round(lon * 100000));
		System.arraycopy(c, 0, b, 12, c.length);
		return b;
	}

	/** The phone's clock in its time zone, in seconds since 1970. */
	static byte[] time(long ms, java.util.TimeZone zone) {
		byte[] b = new byte[4];

		put(b, 0, (int) ((ms + zone.getOffset(ms)) / 1000));
		return b;
	}

	private static void put(byte[] b, int at, int v) {
		for (int i = 0; i < 4; i++)
			b[at + i] = (byte) (v >> 8 * i);
	}
}

package net.pp5pk.aprsng;

public final class AnnouncementTest {
	private static int done, bad;

	private static void is(String what, Object got, Object want) {
		done++;
		if (!java.util.Objects.equals(got, want)) {
			bad++;
			System.out.println("WRONG " + what + ": " + got + ", not " + want);
		}
	}

	private static String hex(byte[] b) {
		StringBuilder s = new StringBuilder();
		for (byte x : b)
			s.append(String.format("%02X ", x));
		return s.toString().trim();
	}

	public static void main(String[] a) {
		is("as phone_test.c reads it", hex(Announcement.of("PP5PK", -26.111672, -49.801661, 12500)), "4E 47 01 03 21 28 D8 FF 3A 02 B4 FF 50 50 35 50 4B");
		is("old", Announcement.of("PP5PK", 1, 1, 99999999L)[3], (byte) 255);
		is("the time here", hex(Announcement.time(1798761600000L + 3 * 3600000L, java.util.TimeZone.getTimeZone("America/Sao_Paulo"))), "80 EC 36 6B");
		is("both fit", Announcement.of("AB1CDE", -90, -180, 0).length + 4 + Announcement.time(0, java.util.TimeZone.getDefault()).length + 4 <= 31, true);
		is("call", Announcement.call(" pp5pk-7 "), "PP5PK");
		for (String w : new String[] { "", "PP", "PP5ABCD", "ABC", "123", "PP5 A", "-7" })
			is("not a call: " + w, Announcement.call(w), null);
		System.out.println(done + " checks, " + bad + " wrong");
		System.exit(bad == 0 ? 0 : 1);
	}
}

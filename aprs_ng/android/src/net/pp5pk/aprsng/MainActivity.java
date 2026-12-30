package net.pp5pk.aprsng;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.location.Location;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.widget.Button;
import android.widget.EditText;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

public final class MainActivity extends Activity {
	private final Handler main = new Handler(Looper.getMainLooper());
	private EditText call;
	private Button go;
	private TextView what, more;
	private boolean asked;

	private final Runnable second = new Runnable() {
		@Override
		public void run() {
			show();
			main.postDelayed(this, 1000);
		}
	};

	@Override
	protected void onCreate(Bundle b) {
		super.onCreate(b);
		setContentView(R.layout.main);
		call = findViewById(R.id.call);
		go = findViewById(R.id.go);
		what = findViewById(R.id.what);
		more = findViewById(R.id.more);
		if (b == null)
			call.setText(prefs().getString(PositionService.CALL, ""));
		go.setOnClickListener(v -> press());
	}

	@Override
	protected void onStart() {
		super.onStart();
		PositionService.changed = this::show;
		main.post(second);
	}

	@Override
	protected void onStop() {
		main.removeCallbacks(second);
		PositionService.changed = null;
		super.onStop();
	}

	private SharedPreferences prefs() {
		return getSharedPreferences(PositionService.PREFS, MODE_PRIVATE);
	}

	private static boolean runs() {
		return PositionService.state != PositionService.State.OFF && PositionService.state != PositionService.State.NO_PERMISSION;
	}

	private void press() {
		if (runs()) {
			stopService(new Intent(this, PositionService.class));
			return;
		}
		String c = Announcement.call(call.getText().toString());
		if (c == null) {
			call.setError(getString(R.string.bad_call));
			call.requestFocus();
			return;
		}
		prefs().edit().putString(PositionService.CALL, call.getText().toString().trim()).apply();
		if (!PositionService.allowed(this) || !asked) {
			List<String> want = new ArrayList<>();

			asked = true;
			want.add(Manifest.permission.ACCESS_FINE_LOCATION);
			want.add(Manifest.permission.ACCESS_COARSE_LOCATION);
			if (Build.VERSION.SDK_INT >= 31)
				want.add(Manifest.permission.BLUETOOTH_ADVERTISE);
			if (Build.VERSION.SDK_INT >= 33)
				want.add(Manifest.permission.POST_NOTIFICATIONS);
			requestPermissions(want.toArray(new String[0]), 1);
			return;                          // on with onRequestPermissionsResult, at once if there is nothing to ask
		}
		begin(c);
	}

	@Override
	public void onRequestPermissionsResult(int code, String[] names, int[] results) {
		String c = Announcement.call(call.getText().toString());

		if (c != null && PositionService.allowed(this))
			begin(c);
		else if (names.length > 0) {
			PositionService.state = PositionService.State.NO_PERMISSION;
			show();
		}
	}

	private void begin(String c) {
		startForegroundService(new Intent(this, PositionService.class).putExtra(PositionService.CALL, c));
	}

	private void show() {
		PositionService.State s = PositionService.state;
		String t = "";

		go.setText(runs() ? R.string.stop : R.string.start);
		call.setEnabled(!runs());
		what.setText(PositionService.title(s));
		switch (s) {
		case WAIT:          t = getString(R.string.st_wait_more); break;
		case BLUETOOTH_OFF: t = getString(R.string.st_bt_more); break;
		case LOCATION_OFF:  t = getString(R.string.st_loc_more); break;
		case CANNOT:        t = getString(R.string.st_cannot_more, PositionService.error); break;
		case NO_PERMISSION: t = getString(R.string.st_perm_more); break;
		case ON: {
			Location l = PositionService.last;
			if (l != null) {
				long age = PositionService.age(l) / 1000;
				t = String.format(Locale.US, "%.5f, %.5f · ±%.0f m", l.getLatitude(), l.getLongitude(), l.getAccuracy()) + "\n"
					+ (age < 60 ? getString(R.string.age_s, age) : getString(R.string.age_m, age / 60));
			}
			break;
		}
		default:
		}
		more.setText(t);
	}
}

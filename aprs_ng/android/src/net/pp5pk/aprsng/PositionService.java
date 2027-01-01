package net.pp5pk.aprsng;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.AdvertiseData;
import android.bluetooth.le.AdvertisingSet;
import android.bluetooth.le.AdvertisingSetCallback;
import android.bluetooth.le.AdvertisingSetParameters;
import android.bluetooth.le.BluetoothLeAdvertiser;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;

import java.util.TimeZone;

/** Keeps the position and announces it, also with the screen off, until it is stopped. */
public final class PositionService extends Service implements LocationListener {
	enum State { OFF, WAIT, ON, BLUETOOTH_OFF, LOCATION_OFF, CANNOT, NO_PERMISSION }

	static final String STOP = "stop", CALL = "call", PREFS = "aprs_ng";
	private static final long EVERY_MS = 20000, LOOK_MS = 5000, GPS_WINS_MS = 90000;
	private static final int NOTE = 1;

	/* what the screen shows; all on the main thread */
	static State state = State.OFF;
	static int error;
	static Location last;
	static Runnable changed;

	private final Handler main = new Handler(Looper.getMainLooper());
	private LocationManager locations;
	private BluetoothLeAdvertiser advertiser;
	private AdvertisingSet set;
	private boolean announcing, noTime;     // noTime: this phone has no room for it
	private String call;
	private State shown;

	private final AdvertisingSetCallback heard = new AdvertisingSetCallback() {
		@Override
		public void onAdvertisingSetStarted(AdvertisingSet s, int txPower, int status) {
			main.post(() -> {
				if (!announcing)
					return;
				if (status == ADVERTISE_SUCCESS) {
					set = s;
					error = 0;
				} else {
					announcing = false;
					if (status == ADVERTISE_FAILED_DATA_TOO_LARGE && !noTime)
						noTime = true;
					else
						error = status;
				}
				look();
			});
		}
	};

	private final BroadcastReceiver switches = new BroadcastReceiver() {
		@Override
		public void onReceive(Context c, Intent i) {
			if (BluetoothAdapter.ACTION_STATE_CHANGED.equals(i.getAction())) {
				silence();
				error = 0;
			}
			look();
		}
	};

	private final Runnable again = new Runnable() {
		@Override
		public void run() {
			look();
			main.postDelayed(this, LOOK_MS);
		}
	};

	static boolean allowed(Context c) {
		return has(c, Manifest.permission.ACCESS_FINE_LOCATION)
			&& (Build.VERSION.SDK_INT < 31 || has(c, Manifest.permission.BLUETOOTH_ADVERTISE));
	}

	private static boolean has(Context c, String p) {
		return c.checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED;
	}

	@Override
	public IBinder onBind(Intent i) {
		return null;
	}

	@Override
	public int onStartCommand(Intent i, int flags, int id) {
		if (i == null || STOP.equals(i.getAction())) {
			stopSelf();
			return START_NOT_STICKY;
		}
		call = i.getStringExtra(CALL);
		if (call == null || !allowed(this)) {
			stopSelf();
			return START_NOT_STICKY;
		}
		if (locations == null) {
			locations = getSystemService(LocationManager.class);
			state = State.WAIT;
			error = 0;
			if (!foreground())
				return START_NOT_STICKY;
			IntentFilter f = new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED);
			f.addAction(LocationManager.PROVIDERS_CHANGED_ACTION);
			registerReceiver(switches, f);
			listen(LocationManager.GPS_PROVIDER);
			listen(LocationManager.NETWORK_PROVIDER);
			main.post(again);
		}
		look();
		return START_NOT_STICKY;
	}

	private boolean foreground() {
		getSystemService(NotificationManager.class).createNotificationChannel(
			new NotificationChannel("on", getString(R.string.channel), NotificationManager.IMPORTANCE_LOW));
		try {
			if (Build.VERSION.SDK_INT >= 29)
				startForeground(NOTE, note(), ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION);
			else
				startForeground(NOTE, note());
			return true;
		} catch (RuntimeException e) {       // the system may refuse it
			locations = null;
			state = State.NO_PERMISSION;
			tell();
			stopSelf();
			return false;
		}
	}

	private Notification note() {
		int fixed = PendingIntent.FLAG_IMMUTABLE;
		PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), fixed);
		PendingIntent stop = PendingIntent.getService(this, 1, new Intent(this, PositionService.class).setAction(STOP), fixed);

		return new Notification.Builder(this, "on").setSmallIcon(R.drawable.ic_note).setContentTitle(getString(title(state)))
			.setContentText(call).setContentIntent(open).setOngoing(true).setShowWhen(false)
			.addAction(new Notification.Action.Builder(null, getString(R.string.stop), stop).build()).build();
	}

	static int title(State s) {
		switch (s) {
		case WAIT:          return R.string.st_wait;
		case ON:            return R.string.st_on;
		case BLUETOOTH_OFF: return R.string.st_bt;
		case LOCATION_OFF:  return R.string.st_loc;
		case CANNOT:        return R.string.st_cannot;
		case NO_PERMISSION: return R.string.st_perm;
		default:            return R.string.st_off;
		}
	}

	private void listen(String provider) {
		try {
			if (!locations.getAllProviders().contains(provider))
				return;
			locations.requestLocationUpdates(provider, EVERY_MS, 0, this, Looper.getMainLooper());
			Location l = locations.getLastKnownLocation(provider);
			if (l != null && age(l) < 60000)
				onLocationChanged(l);
		} catch (SecurityException e) {
			state = State.NO_PERMISSION;
		}
	}

	static long age(Location l) {
		return (SystemClock.elapsedRealtimeNanos() - l.getElapsedRealtimeNanos()) / 1000000;
	}

	@Override
	public void onLocationChanged(Location l) {
		/* the network's position is a rough one: only when there is none from the satellites */
		if (last != null && !LocationManager.GPS_PROVIDER.equals(l.getProvider())
				&& LocationManager.GPS_PROVIDER.equals(last.getProvider()) && age(last) < GPS_WINS_MS)
			return;
		last = l;
		look();
	}

	@Override
	public void onProviderEnabled(String p) { look(); }

	@Override
	public void onProviderDisabled(String p) { look(); }

	@Override
	@SuppressWarnings("deprecation")
	public void onStatusChanged(String p, int s, Bundle b) { }   // Android 9 and older call it

	/** What is the matter now, and the newest position on the air. */
	private void look() {
		if (locations == null)
			return;
		BluetoothAdapter a = getSystemService(BluetoothManager.class).getAdapter();

		if (!allowed(this)) {
			silence();
			state = State.NO_PERMISSION;
		} else if (a == null || (error != 0 && a.isEnabled())) {
			state = State.CANNOT;
		} else if (!a.isEnabled()) {
			silence();
			state = State.BLUETOOTH_OFF;
		} else if (Build.VERSION.SDK_INT >= 28 && !locations.isLocationEnabled()) {
			silence();
			state = State.LOCATION_OFF;
		} else if (last == null || age(last) > 180000) {
			silence();
			state = State.WAIT;
		} else {
			announce(a);
			state = error != 0 ? State.CANNOT : State.ON;
		}
		tell();
	}

	private void announce(BluetoothAdapter a) {
		AdvertiseData.Builder what = new AdvertiseData.Builder().addManufacturerData(Announcement.COMPANY,
			Announcement.of(call, last.getLatitude(), last.getLongitude(), age(last)));

		if (!noTime)
			what.addManufacturerData(Announcement.COMPANY_TIME, Announcement.time(System.currentTimeMillis(), TimeZone.getDefault()));
		AdvertiseData d = what.build();

		try {
			if (set != null) {
				set.setAdvertisingData(d);
				return;
			}
			if (announcing)
				return;                      // on its way
			advertiser = a.getBluetoothLeAdvertiser();
			if (advertiser == null) {
				error = -1;
				return;
			}
			announcing = true;
			/* four times a second: the radio listens half of the time */
			advertiser.startAdvertisingSet(new AdvertisingSetParameters.Builder().setLegacyMode(true).setConnectable(false)
				.setScannable(false).setInterval(AdvertisingSetParameters.INTERVAL_MEDIUM)
				.setTxPowerLevel(AdvertisingSetParameters.TX_POWER_HIGH).build(), d, null, null, null, heard);
		} catch (SecurityException e) {
			state = State.NO_PERMISSION;
		} catch (IllegalArgumentException | IllegalStateException e) {
			announcing = false;
			if (!noTime && e instanceof IllegalArgumentException) {
				noTime = true;               // too long for it, perhaps
				announce(a);
				return;
			}
			error = -2;
		}
	}

	private void silence() {
		set = null;
		if (!announcing)
			return;
		announcing = false;
		try {
			advertiser.stopAdvertisingSet(heard);
		} catch (SecurityException | IllegalStateException e) {
			/* Bluetooth is off: it has stopped */
		}
	}

	private void tell() {
		if (state != shown && locations != null) {
			shown = state;
			getSystemService(NotificationManager.class).notify(NOTE, note());
		}
		if (changed != null)
			changed.run();
	}

	@Override
	public void onDestroy() {
		main.removeCallbacksAndMessages(null);
		if (locations != null) {
			locations.removeUpdates(this);
			unregisterReceiver(switches);
			silence();
			locations = null;
			state = State.OFF;
		}
		last = null;
		if (changed != null)
			changed.run();
		super.onDestroy();
	}
}

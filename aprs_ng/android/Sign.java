import com.android.apksig.ApkSigner;
import java.io.File;
import java.io.FileInputStream;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.cert.X509Certificate;
import java.util.List;

/** Sign.java in.apk out.apk key.p12, with the password in the environment: KEY_PASS */
public final class Sign {
	public static void main(String[] a) throws Exception {
		char[] pass = System.getenv("KEY_PASS").toCharArray();
		KeyStore k = KeyStore.getInstance("PKCS12");
		try (FileInputStream f = new FileInputStream(a[2])) {
			k.load(f, pass);
		}
		String name = k.aliases().nextElement();
		ApkSigner.SignerConfig who = new ApkSigner.SignerConfig.Builder("key", (PrivateKey) k.getKey(name, pass),
			List.of((X509Certificate) k.getCertificate(name))).build();
		new ApkSigner.Builder(List.of(who)).setInputApk(new File(a[0])).setOutputApk(new File(a[1])).setV1SigningEnabled(false)
			.setV2SigningEnabled(true).setV3SigningEnabled(true).setAlignFileSize(true).build().sign();
	}
}

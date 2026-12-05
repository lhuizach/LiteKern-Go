// Go Family: one screen that shows the parents' page (server/family/app) from inside the app.
package app.litekern.family;

import android.Manifest;
import android.app.Activity;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.view.WindowInsets;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import com.google.firebase.FirebaseApp;
import com.google.firebase.messaging.FirebaseMessaging;

import java.io.ByteArrayInputStream;
import java.io.IOException;

public class MainActivity extends Activity {
    // A made-up address that never leaves the phone: its files come out of the app.
    private static final String HOST = "gofamily.invalid";
    // The pop-ups' channel: the server's messages name it (supabase/functions/fam-push).
    private static final String ASKS = "asks";

    private WebView web;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        WebView.setWebContentsDebuggingEnabled((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0);

        web = new WebView(this);
        web.setBackgroundColor(Color.TRANSPARENT);
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);       // the page keeps the sign-in there
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        web.setWebViewClient(new Pages());
        // Only the app's own page is ever loaded, so only it can reach this.
        web.addJavascriptInterface(new Push(), "GoFamilyApp");

        NotificationChannel asks = new NotificationChannel(ASKS, getString(R.string.asks_channel),
                NotificationManager.IMPORTANCE_HIGH);       // high: it pops up
        getSystemService(NotificationManager.class).createNotificationChannel(asks);

        FrameLayout frame = new FrameLayout(this);
        frame.addView(web);
        // From Android 15 an app draws under the system bars: keep the page clear of them and of the keyboard.
        if (Build.VERSION.SDK_INT >= 35) {
            frame.setOnApplyWindowInsetsListener((v, insets) -> {
                Insets i = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()
                        | WindowInsets.Type.ime());
                v.setPadding(i.left, i.top, i.right, i.bottom);
                return WindowInsets.CONSUMED;
            });
        }
        setContentView(frame);
        web.loadUrl("https://" + HOST + "/index.html");
    }

    private class Pages extends WebViewClient {
        // Nothing but the app's own page is ever opened.
        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            return !HOST.equals(request.getUrl().getHost());
        }

        @Override
        public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
            if (!HOST.equals(request.getUrl().getHost()))
                return null;                // the family server, over the network
            String path = request.getUrl().getPath();
            if (path != null && path.length() > 1 && !path.contains("..")) {
                try {
                    return new WebResourceResponse(type(path), "utf-8", getAssets().open("web" + path));
                } catch (IOException e) {
                    // not one of ours
                }
            }
            return new WebResourceResponse("text/plain", "utf-8", 404, "Not Found", null,
                    new ByteArrayInputStream(new byte[0]));
        }
    }

    // What the page needs for pop-ups. Nothing goes to Google until a signed-in page asks for the
    // address (automatic start is off in the manifest). Called off the main thread.
    private class Push {
        private volatile String token = "";
        private volatile boolean busy;

        // A copy built without google-services.json has no Firebase project, so no pop-ups.
        private boolean set() {
            return !FirebaseApp.getApps(MainActivity.this).isEmpty();
        }

        @JavascriptInterface
        public String pushState() {
            if (!set())
                return "none";
            NotificationManager m = getSystemService(NotificationManager.class);
            NotificationChannel c = m.getNotificationChannel(ASKS);
            boolean on = m.areNotificationsEnabled() && c != null
                    && c.getImportance() != NotificationManager.IMPORTANCE_NONE;
            return on ? "on" : "off";
        }

        // Android 13 and later: pop-ups need the parent's yes.
        @JavascriptInterface
        public void pushAsk() {
            if (set() && Build.VERSION.SDK_INT >= 33
                    && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
                runOnUiThread(() -> requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, 1));
        }

        // This phone's address for pop-ups; "" until Firebase has answered, so the page asks again.
        @JavascriptInterface
        public String pushToken() {
            if (set() && token.isEmpty() && !busy) {
                busy = true;
                FirebaseMessaging.getInstance().getToken().addOnCompleteListener(t -> {
                    if (t.isSuccessful() && t.getResult() != null)
                        token = t.getResult();
                    busy = false;
                });
            }
            return token;
        }

        // Signed out: the address is thrown away, so nothing more can be sent to it.
        @JavascriptInterface
        public void pushForget() {
            if (!set())
                return;
            token = "";
            busy = true;
            FirebaseMessaging.getInstance().deleteToken().addOnCompleteListener(t -> busy = false);
        }

        @JavascriptInterface
        public void pushSettings() {
            runOnUiThread(() -> startActivity(new Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS)
                    .putExtra(Settings.EXTRA_APP_PACKAGE, getPackageName())));
        }
    }

    private static String type(String path) {
        if (path.endsWith(".html")) return "text/html";
        if (path.endsWith(".js")) return "text/javascript";
        if (path.endsWith(".css")) return "text/css";
        if (path.endsWith(".ttf")) return "font/ttf";
        if (path.endsWith(".png")) return "image/png";
        return "text/plain";
    }

    // Back closes a sheet or goes to Today first; the page says whether it had anywhere to go.
    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        web.evaluateJavascript("typeof goBack === 'function' && goBack()", went -> {
            if (!"true".equals(went))
                moveTaskToBack(true);
        });
    }

    @Override
    protected void onResume() {
        super.onResume();
        web.onResume();
    }

    @Override
    protected void onPause() {
        web.onPause();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        web.destroy();
        super.onDestroy();
    }
}

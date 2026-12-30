package com.jumatt.jsrfunleashed;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/**
 * Archipelago fork: the client's windows on Android, as panels over the game.
 *
 * On Windows these are the Archipelago menu's windows (Connect, Play Offline, Tracker, Custom Graffiti). Here the settings (the gear)
 * have an Archipelago entry that opens them. The tracker and Custom Graffiti are drawn by {@link ApPanelView} from the
 * same layouts as on Windows (port/rando/rando_tracker_view.c and rando_graffiti_view.c, through
 * port/rando/rando_android.c). The game keeps running underneath.
 */
final class Archipelago {
    private Archipelago() { }

    /* port/rando/rando_android.c */
    static native String nativeStatus();
    static native void nativeRequest(int what);          /* 1 connect (archipelago.txt again), 2 disconnect, 3 use this save */
    static native void nativeTrackerOpen();
    static native void nativeTrackerClose();
    static native int nativeTrackerTick();
    static native Object[] nativeTrackerLayout(int w, int h, float scale);
    static native int nativeTrackerTap(int x, int y);
    static native int nativeTrackerScroll(int x, int y, int dy);
    static native String nativeTrackerTitle();
    static native void nativeGrfOpen();
    static native void nativeGrfClose();
    static native Object[] nativeGrfLayout(int w, int h, float scale);
    static native int nativeGrfTap(int x, int y, boolean twice);
    static native int nativeGrfScroll(int x, int y, int dy);
    static native int[] nativeGrfPicture(int design);
    static native void nativeGrfPut(byte[] data);
    static native void nativeGrfSay(String text);
    static native String nativeOfflineOptions();
    static native String nativeOfflineHelp(int option);
    static native String nativeOfflineMake(int[] values, long number);
    static native String nativeOfflineLast();

    static final int PICK_PICTURE = 0x4150;

    /* ---- the layouts' four fonts: 12, 14, 14 semibold and 17 bold at 96 dpi, times the scale ---- */
    private static final Paint[] sFont = new Paint[4];
    private static float sScale;

    static Paint font(int f) {
        if (f < 0 || f > 3) f = 1;
        return sFont[f];
    }

    static void setScale(float scale) {
        if (scale == sScale && sFont[0] != null) return;
        sScale = scale;
        float[] px = { 12, 14, 14, 17 };
        Typeface[] face = {
            Typeface.create("sans-serif", Typeface.NORMAL), Typeface.create("sans-serif", Typeface.NORMAL),
            Typeface.create("sans-serif-medium", Typeface.NORMAL), Typeface.create("sans-serif", Typeface.BOLD),
        };
        for (int i = 0; i < 4; i++) {
            Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            p.setTypeface(face[i]);
            p.setTextSize(px[i] * scale);
            sFont[i] = p;
        }
    }

    /** Called from the native layouts: a text's width in pixels. */
    static int measure(int f, String s) {
        if (sFont[0] == null) setScale(1);
        return (int) Math.ceil(font(f).measureText(s));
    }

    /* ---- archipelago.txt (server=, slot=, password=, and offline= for Play offline), beside the settings file ---- */
    static File configFile(Activity a) {
        return new File(a.getExternalFilesDir(null), "archipelago.txt");
    }

    static String[] readConfig(Activity a) {
        String[] v = { "", "", "", "" };
        try (FileInputStream in = new FileInputStream(configFile(a))) {
            String text = new String(readAll(in, 1 << 20), StandardCharsets.UTF_8);
            for (String line : text.split("\n")) {
                line = line.trim();
                int eq = line.indexOf('=');
                if (line.startsWith("#") || eq < 0) continue;
                String k = line.substring(0, eq).trim(), val = line.substring(eq + 1).trim();
                if (k.equals("server")) v[0] = val;
                else if (k.equals("slot")) v[1] = val;
                else if (k.equals("password")) v[2] = val;
                else if (k.equals("offline")) v[3] = val;
            }
        } catch (Exception e) {
            /* none yet */
        }
        return v;
    }

    static boolean writeConfig(Activity a, String server, String slot, String password) {
        return writeConfig(a, server, slot, password, "");
    }

    /** offline: Play offline's seed, played in place of the server ("" to connect). */
    static boolean writeConfig(Activity a, String server, String slot, String password, String offline) {
        String text = "# JSRF Archipelago: the server and slot to connect to (the Connect screen writes this)\n"
                + "server=" + server + "\nslot=" + slot + "\npassword=" + password + "\n";
        if (!offline.isEmpty())
            text += "# Play offline: this seed (in the offline folder) is played instead of connecting\noffline=" + offline + "\n";
        File f = configFile(a), tmp = new File(f.getPath() + ".tmp");
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            return false;
        }
        return tmp.renameTo(f);
    }

    static byte[] readAll(InputStream in, int max) throws java.io.IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0) {
            out.write(buf, 0, n);
            if (out.size() > max) throw new java.io.IOException("too big");
        }
        return out.toByteArray();
    }

    private static AlertDialog.Builder dialog(Activity a) {
        return new AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert);
    }

    /** Views in the dialogs' own look (the game's activity has the old theme). */
    private static Context ui(Activity a) {
        return new ContextThemeWrapper(a, android.R.style.Theme_DeviceDefault_Dialog_Alert);
    }

    private static int dp(Activity a, float v) {
        return (int) (v * a.getResources().getDisplayMetrics().density + 0.5f);
    }

    /** As the game starts: no server and slot yet, so ask for them. */
    static void onGameStart(Activity a) {
        String[] c = readConfig(a);
        if ((c[0].isEmpty() || c[1].isEmpty()) && c[3].isEmpty())
            new Handler(Looper.getMainLooper()).postDelayed(() -> {
                if (!a.isFinishing()) connect(a);
            }, 1500);
    }

    /** The Archipelago entry in the settings. */
    static void menu(Activity a) {
        String[] items = { "Connect...", "Play offline...", "Tracker", "Custom Graffiti", "Use this save", "Disconnect" };
        dialog(a).setTitle(nativeStatus())
            .setItems(items, (d, which) -> {
                switch (which) {
                case 0: connect(a); break;
                case 1: offline(a); break;
                case 2: tracker(a); break;
                case 3: graffiti(a); break;
                case 4:
                    dialog(a).setTitle("Use this save")
                        .setMessage("Ties the save you have loaded to this seed, even though it has progress the "
                                + "seed doesn't know about. Use it only for a save you mean to play this seed on.")
                        .setPositiveButton("Use this save", (d2, w2) -> nativeRequest(3))
                        .setNegativeButton("Cancel", null)
                        .show();
                    break;
                default: nativeRequest(2); break;
                }
            })
            .setNegativeButton("Close", null)
            .show();
    }

    /* ---- Connect ---- */
    static void connect(Activity a) {
        String[] c = readConfig(a);
        int pad = dp(a, 20);
        Context u = ui(a);
        LinearLayout col = new LinearLayout(u);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(pad, dp(a, 8), pad, 0);
        EditText server = field(a, col, "Server", "archipelago.gg:38281", c[0], InputType.TYPE_TEXT_VARIATION_URI);
        EditText slot = field(a, col, "Slot name", "your name in the room", c[1], InputType.TYPE_TEXT_VARIATION_PERSON_NAME);
        EditText pass = field(a, col, "Password", "only if the room has one", c[2], InputType.TYPE_TEXT_VARIATION_PASSWORD);
        TextView status = new TextView(u);
        status.setPadding(0, dp(a, 10), 0, dp(a, 4));
        status.setText(nativeStatus());
        col.addView(status);
        ScrollView scroll = new ScrollView(u);
        scroll.addView(col);

        AlertDialog d = dialog(a).setTitle("Archipelago")
            .setView(scroll)
            .setPositiveButton("Connect", null)
            .setNeutralButton("Disconnect", null)
            .setNegativeButton("Close", null)
            .create();
        Handler h = new Handler(Looper.getMainLooper());
        Runnable[] tick = new Runnable[1];
        tick[0] = () -> {
            if (!d.isShowing()) return;
            status.setText(nativeStatus());
            h.postDelayed(tick[0], 500);
        };
        d.setOnShowListener(x -> {
            d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
                String s = server.getText().toString().trim(), n = slot.getText().toString().trim();
                if (s.isEmpty() || n.isEmpty()) {
                    status.setText("Fill in the server and your slot name.");
                    return;
                }
                if (!writeConfig(a, s, n, pass.getText().toString())) {
                    status.setText("Could not save archipelago.txt in the app's folder.");
                    return;
                }
                nativeRequest(1);
                status.setText("Connecting...");
            });
            d.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(v -> nativeRequest(2));
            h.postDelayed(tick[0], 500);
        });
        d.show();
    }

    private static EditText field(Activity a, LinearLayout col, String label, String hint, String value, int variation) {
        TextView l = new TextView(ui(a));
        l.setText(label);
        l.setPadding(0, dp(a, 8), 0, 0);
        col.addView(l);
        EditText e = new EditText(ui(a));
        e.setSingleLine(true);
        e.setHint(hint);
        e.setText(value);
        e.setInputType(InputType.TYPE_CLASS_TEXT | variation);
        col.addView(e);
        return e;
    }

    /* ---- Play offline: a seed made here, for JSRF alone (port/rando/rando_gen.c, through rando_android.c) ---- */
    /** The apworld's panel names as the offline screen heads them (Game Options holds only Goal there). */
    private static String group(String panel) {
        switch (panel) {
        case "Game Options": case "Goal": return "Goal";
        case "Starting Out": return "Starting out";
        case "Multiworld": return "Hints";
        default: return panel;
        }
    }

    static void offline(Activity a) {
        String[] lines = nativeOfflineOptions().split("\n");
        int n = 0, size = 0;
        for (String line : lines) if (!line.isEmpty()) n++;
        final int[] index = new int[n], kind = new int[n], min = new int[n], max = new int[n], def = new int[n];
        final String[] name = new String[n];
        final int[][] choice = new int[n][];
        final View[] control = new View[n];
        final CheckBox[] random = new CheckBox[n];
        Context u = ui(a);
        int pad = dp(a, 20);
        LinearLayout col = new LinearLayout(u);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(pad, dp(a, 4), pad, dp(a, 8));
        TextView intro = new TextView(u);
        intro.setText("A seed made here for JSRF alone (no server, no other players), with the apworld's options and "
                + "defaults. Tap an option's name to read what it does.");
        intro.setPadding(0, 0, 0, dp(a, 6));
        col.addView(intro);
        String group = "";
        int k = 0;
        for (String line : lines) {
            if (line.isEmpty()) continue;
            String[] f = line.split("\t", -1);
            index[k] = Integer.parseInt(f[0]);
            name[k] = f[1];
            kind[k] = Integer.parseInt(f[2]);
            min[k] = Integer.parseInt(f[3]);
            max[k] = Integer.parseInt(f[4]);
            def[k] = Integer.parseInt(f[5]);
            int value = Integer.parseInt(f[6]);
            size = Math.max(size, index[k] + 1);
            String g = group(f[8]);
            if (!g.equals(group)) {
                group = g;
                TextView h = new TextView(u);
                h.setText(g);
                h.setTypeface(Typeface.DEFAULT_BOLD);
                h.setTextSize(16);
                h.setPadding(0, dp(a, 12), 0, dp(a, 2));
                col.addView(h);
            }
            LinearLayout row = new LinearLayout(u);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            TextView label = new TextView(u);
            label.setText(name[k]);
            label.setPaintFlags(label.getPaintFlags() | Paint.UNDERLINE_TEXT_FLAG);
            label.setPadding(0, dp(a, 6), dp(a, 8), dp(a, 6));
            final int opt = index[k], kk = k;
            label.setOnClickListener(v -> dialog(a).setTitle(name[kk]).setMessage(nativeOfflineHelp(opt))
                    .setPositiveButton("OK", null).show());
            row.addView(label, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            if (kind[k] == 0) {                                   /* a number, or Random */
                EditText e = new EditText(u);
                e.setInputType(InputType.TYPE_CLASS_NUMBER);
                e.setSingleLine(true);
                e.setHint(min[k] + "-" + max[k]);
                e.setText(String.valueOf(value < 0 ? def[k] : value));
                e.setMinEms(3);
                CheckBox r = new CheckBox(u);
                r.setText("Random");
                r.setChecked(value < 0);
                e.setEnabled(value >= 0);
                r.setOnCheckedChangeListener((b, on) -> e.setEnabled(!on));
                row.addView(e);
                row.addView(r);
                control[k] = e;
                random[k] = r;
            } else {                                              /* Random, then the choices */
                String[] c = f[7].isEmpty() ? new String[0] : f[7].split(";");
                String[] names = new String[c.length + 1];
                choice[k] = new int[c.length + 1];
                names[0] = "Random";
                choice[k][0] = -1;
                int sel = 0;
                for (int j = 0; j < c.length; j++) {
                    int eq = c[j].lastIndexOf('=');
                    names[j + 1] = c[j].substring(0, eq);
                    choice[k][j + 1] = Integer.parseInt(c[j].substring(eq + 1));
                    if (choice[k][j + 1] == value) sel = j + 1;
                }
                Spinner sp = new Spinner(u);
                ArrayAdapter<String> ad = new ArrayAdapter<>(u, android.R.layout.simple_spinner_item, names);
                ad.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
                sp.setAdapter(ad);
                sp.setSelection(sel);
                row.addView(sp);
                control[k] = sp;
            }
            col.addView(row);
            k++;
        }
        final int count = size;
        TextView sl = new TextView(u);
        sl.setText("Seed number");
        sl.setTypeface(Typeface.DEFAULT_BOLD);
        sl.setTextSize(16);
        sl.setPadding(0, dp(a, 12), 0, dp(a, 2));
        col.addView(sl);
        EditText seed = new EditText(u);
        seed.setInputType(InputType.TYPE_CLASS_NUMBER);
        seed.setSingleLine(true);
        seed.setHint("Empty: a new seed");
        col.addView(seed);
        LinearLayout tools = new LinearLayout(u);
        tools.setOrientation(LinearLayout.HORIZONTAL);
        Button defaults = new Button(u);
        defaults.setText("Defaults");
        Button spoiler = new Button(u);
        spoiler.setText("Spoiler log");
        tools.addView(defaults);
        tools.addView(spoiler);
        col.addView(tools);
        ScrollView scroll = new ScrollView(u);
        scroll.addView(col);

        final String last = nativeOfflineLast();
        spoiler.setEnabled(!last.isEmpty());
        spoiler.setOnClickListener(v -> spoiler(a, last));
        defaults.setOnClickListener(v -> {
            for (int j = 0; j < control.length; j++) {
                if (kind[j] == 0) {
                    ((EditText) control[j]).setText(String.valueOf(def[j]));
                    random[j].setChecked(false);
                } else {
                    Spinner sp = (Spinner) control[j];
                    for (int c = 1; c < choice[j].length; c++) if (choice[j][c] == def[j]) sp.setSelection(c);
                }
            }
        });
        AlertDialog.Builder b = dialog(a).setTitle("Play offline")
            .setView(scroll)
            .setPositiveButton("Make seed and play", null)
            .setNegativeButton("Close", null);
        if (!last.isEmpty()) b.setNeutralButton("Continue " + last, null);
        AlertDialog d = b.create();
        d.setOnShowListener(x -> {
            d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
                int[] values = new int[count];
                for (int j = 0; j < control.length; j++) {
                    if (kind[j] == 0) {
                        if (random[j].isChecked()) { values[index[j]] = -1; continue; }
                        int val;
                        try { val = Integer.parseInt(((EditText) control[j]).getText().toString().trim()); }
                        catch (NumberFormatException e) { val = Integer.MIN_VALUE; }
                        if (val < min[j] || val > max[j]) {
                            say(a, name[j] + ": a number from " + min[j] + " to " + max[j] + ", or tick Random.");
                            return;
                        }
                        values[index[j]] = val;
                    } else {
                        int sel = ((Spinner) control[j]).getSelectedItemPosition();
                        values[index[j]] = choice[j][Math.max(0, sel)];
                    }
                }
                long number = 0;
                String sn = seed.getText().toString().trim();
                if (!sn.isEmpty()) {
                    try { number = Long.parseLong(sn); } catch (NumberFormatException e) { number = -1; }
                    if (number < 1 || number > 9999999999L) {
                        say(a, "The seed number is a whole number from 1 to 9999999999 (or leave it empty for a new seed).");
                        return;
                    }
                }
                String[] r = nativeOfflineMake(values, number).split("\t");
                if (!r[0].equals("OK")) {
                    say(a, "No seed was made: " + (r.length > 1 ? r[1] : "?"));
                    return;
                }
                if (!play(a, r[1])) return;
                d.dismiss();
                dialog(a).setTitle(r[1] + " is ready")
                    .setMessage(r[2] + " locations. Start a New Game, or load a save that isn't tied to another seed, "
                            + "to play it. The tracker (settings > Archipelago > Tracker) shows what's in logic and has "
                            + "the hints; the spoiler log is under Play offline.")
                    .setPositiveButton("OK", null).show();
            });
            if (!last.isEmpty())
                d.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(v -> { if (play(a, last)) d.dismiss(); });
        });
        d.show();
    }

    /** archipelago.txt names the seed (the server and slot kept for Connect), and the game starts it. */
    private static boolean play(Activity a, String seed) {
        String[] c = readConfig(a);
        if (!writeConfig(a, c[0], c[1], c[2], seed)) {
            say(a, "Could not save archipelago.txt in the app's folder.");
            return false;
        }
        nativeRequest(1);
        return true;
    }

    private static void say(Activity a, String text) {
        dialog(a).setMessage(text).setPositiveButton("OK", null).show();
    }

    private static void spoiler(Activity a, String seed) {
        File f = new File(new File(a.getExternalFilesDir(null), "offline"), seed + " spoiler.txt");
        String text;
        try (FileInputStream in = new FileInputStream(f)) {
            text = new String(readAll(in, 8 << 20), StandardCharsets.UTF_8);
        } catch (Exception e) {
            say(a, "The spoiler log of " + seed + " could not be read.");
            return;
        }
        Context u = ui(a);
        TextView t = new TextView(u);
        t.setText(text);
        t.setTextIsSelectable(true);
        t.setTypeface(Typeface.MONOSPACE);
        t.setTextSize(12);
        t.setPadding(dp(a, 16), dp(a, 8), dp(a, 16), dp(a, 8));
        ScrollView s = new ScrollView(u);
        s.addView(t);
        dialog(a).setTitle(seed + " spoiler log").setView(s).setPositiveButton("Close", null).show();
    }

    /* ---- the panels: a full-screen dialog with a bar (title, Close) over an ApPanelView ---- */
    private static Dialog panel(Activity a, String title, ApPanelView view, TextView[] titleOut, Runnable onClose) {
        Dialog d = new Dialog(a, android.R.style.Theme_DeviceDefault_NoActionBar);
        LinearLayout col = new LinearLayout(a);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setBackgroundColor(Color.rgb(0x1B, 0x1D, 0x22));
        col.setFitsSystemWindows(true);
        LinearLayout bar = new LinearLayout(a);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(a, 16), dp(a, 2), dp(a, 8), dp(a, 2));
        TextView t = new TextView(a);
        t.setText(title);
        t.setTextSize(16);
        t.setTextColor(Color.WHITE);
        t.setTypeface(Typeface.DEFAULT_BOLD);
        bar.addView(t, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        Button close = new Button(a);
        close.setText("Close");
        close.setOnClickListener(v -> d.dismiss());
        bar.addView(close);
        col.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        col.addView(view, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        d.setContentView(col);
        Window w = d.getWindow();
        if (w != null) {
            w.setLayout(WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT);
            w.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        }
        d.setOnDismissListener(x -> onClose.run());
        if (titleOut != null) titleOut[0] = t;
        return d;
    }

    /* ---- the tracker ---- */
    private static Dialog sTracker;

    static void tracker(Activity a) {
        if (sTracker != null && sTracker.isShowing()) return;
        nativeTrackerOpen();
        ApPanelView view = new ApPanelView(a, new ApPanelView.Source() {
            public Object[] layout(int w, int h, float scale) { return nativeTrackerLayout(w, h, scale); }
            public boolean tap(int x, int y, boolean twice) { return nativeTrackerTap(x, y) != 0; }
            public boolean scroll(int x, int y, int dy) { return nativeTrackerScroll(x, y, dy) != 0; }
            public android.graphics.Bitmap picture(int key) { return null; }
        }, false);
        Handler h = new Handler(Looper.getMainLooper());
        TextView[] title = new TextView[1];
        Runnable[] tick = new Runnable[1];
        sTracker = panel(a, nativeTrackerTitle(), view, title, () -> {
            h.removeCallbacks(tick[0]);
            nativeTrackerClose();
            sTracker = null;
        });
        tick[0] = () -> {
            if (nativeTrackerTick() != 0) {
                view.refresh();
                title[0].setText(nativeTrackerTitle());
            }
            h.postDelayed(tick[0], 200);
        };
        h.post(tick[0]);
        sTracker.show();
    }

    /* ---- Custom Graffiti ---- */
    private static Dialog sGraffiti;
    private static ApPanelView sGraffitiView;
    private static final android.util.LruCache<Integer, android.graphics.Bitmap> sPics =
        new android.util.LruCache<Integer, android.graphics.Bitmap>(48 << 20) {
            @Override protected int sizeOf(Integer k, android.graphics.Bitmap b) { return b.getByteCount(); }
        };

    static void graffiti(Activity a) {
        if (sGraffiti != null && sGraffiti.isShowing()) return;
        nativeGrfOpen();
        ApPanelView view = new ApPanelView(a, new ApPanelView.Source() {
            public Object[] layout(int w, int h, float scale) { return nativeGrfLayout(w, h, scale); }
            public boolean tap(int x, int y, boolean twice) {
                int r = nativeGrfTap(x, y, twice);
                if (r == 2) pickPicture(a);
                return r != 0;
            }
            public boolean scroll(int x, int y, int dy) { return nativeGrfScroll(x, y, dy) != 0; }
            public android.graphics.Bitmap picture(int key) {
                if (key == 0) return null;
                android.graphics.Bitmap b = sPics.get(key);
                if (b != null) return b;
                int[] px = nativeGrfPicture(key & 0xFF);
                if (px == null || px.length < 2) return null;
                b = android.graphics.Bitmap.createBitmap(px, 2, px[0], px[0], px[1], android.graphics.Bitmap.Config.ARGB_8888);
                sPics.put(key, b);
                return b;
            }
        }, true);
        sGraffitiView = view;
        sGraffiti = panel(a, "Custom Graffiti", view, null, () -> {
            nativeGrfClose();
            sGraffiti = null;
            sGraffitiView = null;
            sPics.evictAll();
        });
        sGraffiti.show();
    }

    private static void pickPicture(Activity a) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("image/*");
        try {
            a.startActivityForResult(i, PICK_PICTURE);
        } catch (Exception e) {
            nativeGrfSay("No picture picker on this phone.");
        }
    }

    /** From JsrfActivity.onActivityResult: true when it was the picture picker's answer. */
    static boolean onActivityResult(Activity a, int request, int result, Intent data) {
        if (request != PICK_PICTURE) return false;
        if (result == Activity.RESULT_OK && data != null && data.getData() != null) {
            try (InputStream in = a.getContentResolver().openInputStream(data.getData())) {
                if (in == null) throw new java.io.IOException("no stream");
                nativeGrfPut(readAll(in, 200 << 20));
            } catch (Exception e) {
                nativeGrfSay("That file could not be read");
            }
        }
        if (sGraffitiView != null) sGraffitiView.refresh();
        return true;
    }
}

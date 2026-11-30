package cn.wavemill.chargermonitor;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.text.InputType;
import android.util.Base64;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import org.eclipse.paho.client.mqttv3.*;
import org.eclipse.paho.client.mqttv3.persist.MemoryPersistence;
import org.json.JSONArray;
import org.json.JSONObject;
import java.security.KeyStore;
import java.util.Locale;
import java.util.UUID;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

public class MainActivity extends Activity {
    private static final String TOPIC="charger/test", KEY="charger_mqtt_key";
    private static final int INK=Color.rgb(26,43,57), MUTED=Color.rgb(104,122,132), GREEN=Color.rgb(18,125,100);
    private final Handler handler=new Handler(Looper.getMainLooper());
    private TextView connection, updated; private final TextView[] values=new TextView[4], details=new TextView[4];
    private volatile MqttAsyncClient client; private volatile long lastUpdate=0; private volatile boolean alive=true; private volatile int generation=0;
    private SharedPreferences prefs;
    private int dp(int n){return (int)(n*getResources().getDisplayMetrics().density+0.5f);}
    private GradientDrawable bg(int color,int radius){GradientDrawable d=new GradientDrawable();d.setColor(color);d.setCornerRadius(dp(radius));return d;}
    private TextView text(String s,int size,int color,boolean bold){TextView v=new TextView(this);v.setText(s);v.setTextSize(size);v.setTextColor(color);if(bold)v.setTypeface(Typeface.DEFAULT,Typeface.BOLD);return v;}
    @Override public void onCreate(Bundle b){super.onCreate(b);getWindow().setStatusBarColor(Color.rgb(243,247,245));getWindow().setNavigationBarColor(Color.rgb(243,247,245));getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR); prefs=getSharedPreferences("mqtt_config",MODE_PRIVATE); buildUi(); if(prefs.getBoolean("saved",false)) autoConnect(); else settings(); handler.postDelayed(staleCheck,1000);}
    private void buildUi(){
        ScrollView sc=new ScrollView(this);sc.setFillViewport(true);sc.setBackgroundColor(Color.rgb(243,247,245));SystemBarInsets.apply(sc);LinearLayout root=new LinearLayout(this);root.setOrientation(1);root.setPadding(dp(20),dp(20),dp(20),dp(32));sc.addView(root);setContentView(sc);
        LinearLayout header=new LinearLayout(this);header.setGravity(Gravity.CENTER_VERTICAL);root.addView(header);
        LinearLayout heading=new LinearLayout(this);heading.setOrientation(1);header.addView(heading,new LinearLayout.LayoutParams(0,-2,1));heading.addView(text("CHARGER MONITOR",11,GREEN,true)); TextView title=text("充电状态",28,INK,true);title.setPadding(0,dp(5),0,0);heading.addView(title);
        Button settings=new Button(this);settings.setText("设置");settings.setAllCaps(false);header.addView(settings);settings.setOnClickListener(v->settings());
        Button provision=new Button(this);provision.setText("蓝牙配置设备 Wi-Fi");provision.setAllCaps(false);root.addView(provision);provision.setOnClickListener(v->startActivity(new android.content.Intent(this,ProvisionActivity.class)));
        LinearLayout banner=new LinearLayout(this);banner.setOrientation(1);banner.setPadding(dp(16),dp(15),dp(16),dp(15));banner.setBackground(bg(Color.WHITE,16));LinearLayout.LayoutParams bp=new LinearLayout.LayoutParams(-1,-2);bp.setMargins(0,dp(22),0,dp(18));root.addView(banner,bp);
        connection=text("●  未连接",15,MUTED,true);banner.addView(connection);updated=text("等待设备数据",12,MUTED,false);updated.setPadding(0,dp(5),0,0);banner.addView(updated);
        TextView sub=text("电池槽",18,INK,true);sub.setPadding(0,0,0,dp(10));root.addView(sub);
        for(int i=0;i<4;i++){LinearLayout card=new LinearLayout(this);card.setOrientation(1);card.setPadding(dp(17),dp(14),dp(17),dp(14));card.setBackground(bg(Color.WHITE,16));LinearLayout.LayoutParams cp=new LinearLayout.LayoutParams(-1,-2);cp.setMargins(0,0,0,dp(10));root.addView(card,cp);LinearLayout row=new LinearLayout(this);row.setGravity(Gravity.CENTER_VERTICAL);card.addView(row);TextView name=text("电池槽 0"+(i+1),15,INK,true);row.addView(name,new LinearLayout.LayoutParams(0,-2,1));values[i]=text("-- V",20,INK,true);row.addView(values[i]);details[i]=text("等待数据",13,MUTED,false);details[i].setPadding(0,dp(8),0,0);card.addView(details[i]);}
        TextView footer=text("数据仅供参考 · 请以实际测量和充电器状态为准",12,MUTED,false);footer.setPadding(0,dp(8),0,0);root.addView(footer);
    }
    private EditText field(LinearLayout box,String hint,String value,int input){EditText e=new EditText(this);e.setSingleLine(true);e.setHint(hint);e.setInputType(input);e.setText(value);box.addView(e);return e;}
    private void settings(){
        LinearLayout box=new LinearLayout(this);box.setOrientation(1);box.setPadding(dp(20),dp(5),dp(20),0);
        EditText host=field(box,"服务器域名",prefs.getString("host","wavemill.cn"),InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_URI);
        EditText port=field(box,"端口",prefs.getString("port","1883"),InputType.TYPE_CLASS_NUMBER);
        EditText user=field(box,"用户名",prefs.getString("user",""),InputType.TYPE_CLASS_TEXT);
        EditText pass=field(box,"密码（留空保留已保存密码）","",InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD);
        CheckBox tls=new CheckBox(this);tls.setText("使用 TLS 加密");tls.setChecked(prefs.getBoolean("tls",false));box.addView(tls);
        TextView warning=text("1883 明文连接会暴露账号和数据。",12,MUTED,false);box.addView(warning);
        AlertDialog dialog=new AlertDialog.Builder(this).setTitle("MQTT 连接设置").setView(box).setNegativeButton("取消",null).setPositiveButton("保存并连接",null).create();
        dialog.setOnShowListener(d->dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            String h=host.getText().toString().trim(),p=port.getText().toString().trim(),u=user.getText().toString().trim(),pw=pass.getText().toString();
            int number;try{number=Integer.parseInt(p);if(number<1||number>65535||h.isEmpty())throw new Exception();}catch(Exception ex){Toast.makeText(this,"请填写有效的服务器和端口",Toast.LENGTH_SHORT).show();return;}
            try{String encrypted=pw.isEmpty()?prefs.getString("password",""):encrypt(pw); prefs.edit().putString("host",h).putString("port",p).putString("user",u).putString("password",encrypted).putBoolean("tls",tls.isChecked()).putBoolean("saved",true).apply();dialog.dismiss();autoConnect();}catch(Exception ex){Toast.makeText(this,"保存密码失败，请检查设备安全设置",Toast.LENGTH_LONG).show();}
        }));dialog.show();
    }
    private SecretKey key() throws Exception {KeyStore ks=KeyStore.getInstance("AndroidKeyStore");ks.load(null);if(!ks.containsAlias(KEY)){KeyGenerator g=KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore");g.init(new KeyGenParameterSpec.Builder(KEY,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT).setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());g.generateKey();}return (SecretKey)ks.getKey(KEY,null);}
    private String encrypt(String p)throws Exception{Cipher c=Cipher.getInstance("AES/GCM/NoPadding");c.init(Cipher.ENCRYPT_MODE,key());return Base64.encodeToString(c.getIV(),Base64.NO_WRAP)+":"+Base64.encodeToString(c.doFinal(p.getBytes(java.nio.charset.StandardCharsets.UTF_8)),Base64.NO_WRAP);}
    private String decrypt(String p)throws Exception{if(p.isEmpty())return "";String[] parts=p.split(":",2);Cipher c=Cipher.getInstance("AES/GCM/NoPadding");c.init(Cipher.DECRYPT_MODE,key(),new GCMParameterSpec(128,Base64.decode(parts[0],Base64.NO_WRAP)));return new String(c.doFinal(Base64.decode(parts[1],Base64.NO_WRAP)),java.nio.charset.StandardCharsets.UTF_8);}
    private void setStatus(String s,int color){runOnUiThread(()->{if(alive){connection.setText("●  "+s);connection.setTextColor(color);}});}
    private void autoConnect(){
        final int run=++generation; final String host=prefs.getString("host",""),port=prefs.getString("port","1883"),user=prefs.getString("user",""),encrypted=prefs.getString("password",""),id="charger-phone-"+UUID.randomUUID().toString().substring(0,12);final boolean tls=prefs.getBoolean("tls",false);setStatus("正在连接",MUTED);
        new Thread(()->{try{
            MqttAsyncClient old=client;if(old!=null){try{old.disconnectForcibly();old.close();}catch(Exception ignored){}} if(!alive||run!=generation)return;
            MqttAsyncClient c=new MqttAsyncClient((tls?"ssl://":"tcp://")+host+":"+port,id,new MemoryPersistence());client=c;
            c.setCallback(new MqttCallbackExtended(){public void connectComplete(boolean reconnect,String uri){if(!alive||run!=generation)return;setStatus("已连接 · 正在订阅",MUTED);try{c.subscribe(TOPIC,1,null,new IMqttActionListener(){public void onSuccess(IMqttToken t){if(run!=generation)return;int[] q=t.getGrantedQos();setStatus(q.length>0&&q[0]!=128?"已连接 · 等待设备数据":"订阅被拒绝，请检查权限",q.length>0&&q[0]!=128?GREEN:Color.RED);}public void onFailure(IMqttToken t,Throwable e){setStatus("订阅失败，请检查权限",Color.RED);}});}catch(Exception e){setStatus("订阅失败",Color.RED);}}
                public void connectionLost(Throwable e){if(run==generation){lastUpdate=0;clearSlots("连接断开，状态未知");setStatus("连接断开 · 正在重连",Color.RED);}} public void deliveryComplete(IMqttDeliveryToken t){} public void messageArrived(String topic,MqttMessage m){if(run==generation)showSlots(new String(m.getPayload(),java.nio.charset.StandardCharsets.UTF_8));}});
            MqttConnectOptions o=new MqttConnectOptions();o.setAutomaticReconnect(true);o.setCleanSession(true);o.setConnectionTimeout(15);if(!user.isEmpty())o.setUserName(user);String pw=decrypt(encrypted);if(!pw.isEmpty())o.setPassword(pw.toCharArray());c.connect(o).waitForCompletion();
        }catch(Exception e){if(run==generation)setStatus("连接失败 · 请检查设置",Color.RED);}}).start();
    }
    private void showSlots(String payload){try{JSONObject j=new JSONObject(payload);JSONArray a=j.optJSONArray("batteries");if(a==null)return;final String[] v=new String[4],d=new String[4];for(int i=0;i<4;i++){v[i]="-- V";d[i]="状态未知";}for(int i=0;i<a.length();i++){JSONObject b=a.getJSONObject(i);int k=b.optInt("slot",0)-1;if(k<0||k>3)continue;v[k]=!b.has("voltage")||b.isNull("voltage")?"-- V":String.format(Locale.US,"%.3f V",b.getDouble("voltage"));switch(b.optString("state","unknown")){case "empty":d[k]="空槽";break;case "fast_charging":d[k]="快速充电中";break;case "trickle_charging":d[k]="涓流充电中";break;case "full":d[k]="已充满";break;case "checking":d[k]="状态识别中";break;default:d[k]="状态未知";}}lastUpdate=android.os.SystemClock.elapsedRealtime();String time=new java.text.SimpleDateFormat("HH:mm:ss",Locale.getDefault()).format(new java.util.Date());runOnUiThread(()->{if(!alive)return;updated.setText("最近更新  "+time);for(int i=0;i<4;i++){values[i].setText(v[i]);details[i].setText(d[i]);}});}catch(Exception ignored){}}
    private void clearSlots(String reason){runOnUiThread(()->{if(!alive)return;updated.setText(reason);for(int i=0;i<4;i++){values[i].setText("-- V");details[i].setText("状态未知");}});}
    private final Runnable staleCheck=new Runnable(){public void run(){if(!alive)return;if(lastUpdate>0&&android.os.SystemClock.elapsedRealtime()-lastUpdate>35000){lastUpdate=0;clearSlots("数据已超过 35 秒未更新，请检查设备");}handler.postDelayed(this,1000);}};
    @Override protected void onDestroy(){alive=false;generation++;handler.removeCallbacks(staleCheck);MqttAsyncClient c=client;if(c!=null)new Thread(()->{try{c.disconnectForcibly();c.close();}catch(Exception ignored){}}).start();super.onDestroy();}
}

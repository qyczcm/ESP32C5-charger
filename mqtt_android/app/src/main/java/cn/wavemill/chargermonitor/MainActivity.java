package cn.wavemill.chargermonitor;

import android.app.Activity;
import android.os.Bundle;
import android.graphics.Color;
import android.text.InputType;
import android.view.Gravity;
import android.widget.*;
import org.eclipse.paho.client.mqttv3.*;
import java.util.UUID;

public class MainActivity extends Activity {
    private EditText host, port, username, password;
    private CheckBox tls;
    private TextView status, messages;
    private Button connect, test;
    private MqttAsyncClient client;
    private static final String TOPIC = "charger/test";

    private EditText field(LinearLayout root, String hint, String value, int type) {
        EditText e = new EditText(this); e.setSingleLine(true); e.setHint(hint); e.setText(value); e.setInputType(type); root.addView(e); return e;
    }
    private void status(String s) { runOnUiThread(() -> status.setText(s)); }
    private void log(String s) { runOnUiThread(() -> messages.setText(s + "\n\n" + messages.getText())); }
    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        ScrollView scroll = new ScrollView(this); LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL); root.setPadding(28,40,28,28); scroll.addView(root); setContentView(scroll);
        TextView title = new TextView(this); title.setText("充电器 · MQTT 测试"); title.setTextSize(25); title.setTextColor(Color.rgb(27,48,78)); root.addView(title);
        TextView note = new TextView(this); note.setText("连接后自动订阅 charger/test。当前页面打开时接收消息。\n明文连接会暴露账号和消息，建议仅用临时测试账号。"); note.setPadding(0,16,0,12); root.addView(note);
        host=field(root,"服务器域名","wavemill.cn",InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_URI);
        port=field(root,"端口","1883",InputType.TYPE_CLASS_NUMBER);
        username=field(root,"MQTT 用户名","",InputType.TYPE_CLASS_TEXT);
        password=field(root,"MQTT 密码","",InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD);
        tls=new CheckBox(this); tls.setText("使用 TLS 加密（服务器须支持）"); root.addView(tls);
        status=new TextView(this); status.setText("未连接"); status.setPadding(0,20,0,12); root.addView(status);
        connect=new Button(this); connect.setText("连接并订阅"); root.addView(connect); connect.setOnClickListener(v -> startConnection());
        test=new Button(this); test.setText("发送测试消息"); test.setEnabled(false); root.addView(test); test.setOnClickListener(v -> publishTest());
        TextView label=new TextView(this); label.setText("收到的消息 · charger/test"); label.setTextSize(18); label.setPadding(0,24,0,8); root.addView(label);
        messages=new TextView(this); messages.setText("等待连接和消息…"); messages.setTextIsSelectable(true); root.addView(messages);
    }
    private void startConnection() {
        final String server=host.getText().toString().trim(), p=port.getText().toString().trim(), user=username.getText().toString().trim(), pass=password.getText().toString();
        if(server.isEmpty() || p.isEmpty()) { status("请填写服务器和端口"); return; }
        final int n; try { n=Integer.parseInt(p); if(n<1||n>65535) throw new NumberFormatException(); } catch(Exception e){status("端口应为 1–65535"); return;}
        connect.setEnabled(false); test.setEnabled(false); status("正在连接…");
        final boolean useTls=tls.isChecked();
        new Thread(() -> {
            try {
                if(client!=null) { try { client.disconnectForcibly(); client.close(); } catch(Exception ignored){} }
                MqttAsyncClient c=new MqttAsyncClient((useTls?"ssl://":"tcp://")+server+":"+n, "charger-phone-"+UUID.randomUUID().toString().substring(0,12), new org.eclipse.paho.client.mqttv3.persist.MemoryPersistence()); client=c;
                c.setCallback(new MqttCallbackExtended() {
                    @Override public void connectComplete(boolean reconnect, String uri) { status("已连接，等待订阅确认…"); try { c.subscribe(TOPIC,1,null,new IMqttActionListener(){ public void onSuccess(IMqttToken t){int[] qos=t.getGrantedQos(); if(qos.length==0 || qos[0]==128){status("服务器拒绝订阅，请检查权限");return;} status("订阅成功，等待新消息：" + TOPIC); runOnUiThread(() -> test.setEnabled(true));} public void onFailure(IMqttToken t,Throwable e){status("订阅失败："+e.getMessage());} }); } catch(Exception e){ status("订阅失败："+e.getMessage()); } }
                    @Override public void connectionLost(Throwable cause){runOnUiThread(() -> test.setEnabled(false)); status("连接断开，正在尝试重连");}
                    @Override public void messageArrived(String topic,MqttMessage m){log(new java.text.SimpleDateFormat("HH:mm:ss",java.util.Locale.getDefault()).format(new java.util.Date()) + "  " + new String(m.getPayload(),java.nio.charset.StandardCharsets.UTF_8));}
                    @Override public void deliveryComplete(IMqttDeliveryToken token){}
                });
                MqttConnectOptions o=new MqttConnectOptions(); o.setAutomaticReconnect(true); o.setCleanSession(true); o.setConnectionTimeout(15); if(!user.isEmpty())o.setUserName(user); if(!pass.isEmpty())o.setPassword(pass.toCharArray());
                c.connect(o).waitForCompletion();
            } catch(Exception e){status("连接失败：" + e.getMessage());} finally {runOnUiThread(() -> connect.setEnabled(true));}
        }).start();
    }
    private void publishTest() {
        MqttAsyncClient c=client; if(c==null || !c.isConnected()){status("尚未连接");return;}
        try { c.publish(TOPIC, "手机自测 hello".getBytes(java.nio.charset.StandardCharsets.UTF_8), 1, false, null, new IMqttActionListener(){ public void onSuccess(IMqttToken t){status("测试消息已发布，等待接收");} public void onFailure(IMqttToken t,Throwable e){status("发布失败："+e.getMessage());} }); } catch(Exception e){status("发布失败："+e.getMessage());}
    }
    @Override protected void onDestroy(){ if(client!=null){try{client.disconnectForcibly();client.close();}catch(Exception ignored){}} super.onDestroy(); }
}

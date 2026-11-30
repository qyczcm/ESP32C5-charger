package cn.wavemill.chargermonitor;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.le.ScanResult;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.widget.*;
import com.espressif.provisioning.*;
import com.espressif.provisioning.listeners.*;
import org.greenrobot.eventbus.EventBus;
import org.greenrobot.eventbus.Subscribe;
import org.greenrobot.eventbus.ThreadMode;
import java.util.ArrayList;
import java.util.LinkedHashMap;

public class ProvisionActivity extends Activity {
    private ESPProvisionManager manager;
    private ESPDevice device;
    private TextView status;
    private LinearLayout devices;
    private EditText ssid, password;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final LinkedHashMap<String, BluetoothDevice> found = new LinkedHashMap<>();
    private boolean active;
    private static final int PERMISSION_REQUEST = 91;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        manager = ESPProvisionManager.getInstance(getApplicationContext());
        ScrollView scroll = new ScrollView(this); SystemBarInsets.apply(scroll);
        LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL); root.setPadding(32, 32, 32, 32); scroll.addView(root); setContentView(scroll);
        TextView title = new TextView(this); title.setText("蓝牙配置 Wi-Fi"); title.setTextSize(24); root.addView(title);
        status = new TextView(this); status.setText("请先在设备正常运行时长按 BOOT 进入配网模式"); status.setPadding(0,20,0,20); root.addView(status);
        Button scan = new Button(this); scan.setText("搜索充电器"); root.addView(scan); scan.setOnClickListener(v -> requestScan());
        devices = new LinearLayout(this); devices.setOrientation(LinearLayout.VERTICAL); root.addView(devices);
        Button networks = new Button(this); networks.setText("扫描附近 Wi-Fi"); root.addView(networks); networks.setOnClickListener(v -> scanNetworks());
        ssid = input(root, "Wi-Fi 名称（也可手动输入）", false);
        password = input(root, "Wi-Fi 密码（开放网络可留空）", true);
        Button send = new Button(this); send.setText("发送 Wi-Fi 配置"); root.addView(send); send.setOnClickListener(v -> provision());
    }
    private EditText input(LinearLayout root, String hint, boolean secret) { EditText e=new EditText(this); e.setHint(hint); e.setSingleLine(true); e.setInputType(InputType.TYPE_CLASS_TEXT | (secret ? InputType.TYPE_TEXT_VARIATION_PASSWORD : 0)); root.addView(e); return e; }
    private void show(String message) { runOnUiThread(() -> { if (active) status.setText(message); }); }
    @Override protected void onStart(){super.onStart();active=true;EventBus.getDefault().register(this);}
    @Override protected void onStop(){active=false;handler.removeCallbacksAndMessages(null);manager.stopBleScan();EventBus.getDefault().unregister(this);super.onStop();}
    @Override protected void onDestroy(){if(device!=null)device.disconnectDevice();super.onDestroy();}
    private void requestScan(){
        String[] permissions = Build.VERSION.SDK_INT >= 31 ? new String[]{Manifest.permission.BLUETOOTH_SCAN,Manifest.permission.BLUETOOTH_CONNECT} : new String[]{Manifest.permission.ACCESS_FINE_LOCATION};
        for(String p:permissions)if(checkSelfPermission(p)!=PackageManager.PERMISSION_GRANTED){requestPermissions(permissions,PERMISSION_REQUEST);return;}
        scan();
    }
    @Override public void onRequestPermissionsResult(int code,String[] permissions,int[] results){super.onRequestPermissionsResult(code,permissions,results);if(code==PERMISSION_REQUEST){for(int r:results)if(r!=PackageManager.PERMISSION_GRANTED){show("需要蓝牙权限才能搜索设备");return;}scan();}}
    @SuppressWarnings("MissingPermission") private void scan(){
        found.clear();devices.removeAllViews();show("正在搜索附近的 Charger 设备…");
        manager.searchBleEspDevices("Charger-",new BleScanListener(){
            public void scanStartFailed(){show("请开启手机蓝牙后重试");}
            public void onFailure(Exception e){show("蓝牙搜索失败，请检查权限及蓝牙状态");}
            public void scanCompleted(){show("搜索结束；如果没有设备，请长按设备 BOOT 5 秒后重试");}
            public void onPeripheralFound(BluetoothDevice b,ScanResult result){
                if(result.getScanRecord()==null || result.getScanRecord().getServiceUuids()==null || result.getScanRecord().getServiceUuids().isEmpty())return;
                String address=b.getAddress(),name=result.getScanRecord().getDeviceName(),uuid=result.getScanRecord().getServiceUuids().get(0).toString();
                runOnUiThread(()->{if(!active||found.containsKey(address))return;found.put(address,b);Button choice=new Button(ProvisionActivity.this);choice.setText(name==null?"充电器 "+address:name);devices.addView(choice);choice.setOnClickListener(v->connect(b,uuid));});
            }
        });
        handler.postDelayed(()->manager.stopBleScan(),15000);
    }
    @SuppressWarnings("MissingPermission") private void connect(BluetoothDevice b,String uuid){
        manager.stopBleScan();device=manager.createESPDevice(ESPConstants.TransportType.TRANSPORT_BLE,ESPConstants.SecurityType.SECURITY_1);device.setProofOfPossession("");show("正在连接蓝牙…");device.connectBLEDevice(b,uuid);
    }
    @Subscribe(threadMode=ThreadMode.MAIN) public void onConnection(DeviceConnectionEvent e){
        if(e.getEventType()==ESPConstants.EVENT_DEVICE_CONNECTED)show("蓝牙已连接。请扫描或填写 Wi-Fi 名称");
        else if(e.getEventType()==ESPConstants.EVENT_DEVICE_CONNECTION_FAILED)show("蓝牙连接失败，请重试");
        else if(e.getEventType()==ESPConstants.EVENT_DEVICE_DISCONNECTED)show("蓝牙已断开；配网成功后可返回首页检查 MQTT");
    }
    private void scanNetworks(){if(device==null){show("请先连接设备");return;}show("正在让设备扫描 Wi-Fi…");device.scanNetworks(new WiFiScanListener(){
        public void onWifiListReceived(ArrayList<WiFiAccessPoint> list){runOnUiThread(()->{if(!active)return;String[] names=new String[list.size()];for(int i=0;i<names.length;i++)names[i]=list.get(i).getWifiName();if(names.length==0){show("没有扫描到网络，可手动输入 Wi-Fi 名称");return;}new AlertDialog.Builder(ProvisionActivity.this).setTitle("选择 Wi-Fi").setItems(names,(d,n)->ssid.setText(names[n])).setNegativeButton("取消",null).show();show("请选择 Wi-Fi");});}
        public void onWiFiScanFailed(Exception e){show("Wi-Fi 扫描失败，请检查蓝牙连接或手动输入名称");}
    });}
    private void provision(){if(device==null){show("请先连接设备");return;}String network=ssid.getText().toString();if(network.isEmpty()){show("请填写 Wi-Fi 名称");return;}show("正在发送 Wi-Fi 配置…");device.provision(network,password.getText().toString(),new ProvisionListener(){
        public void createSessionFailed(Exception e){show("无法建立配网连接，请重新连接设备");}
        public void wifiConfigSent(){show("配置已发送，正在连接 Wi-Fi…");}
        public void wifiConfigFailed(Exception e){show("发送配置失败");}
        public void wifiConfigApplied(){show("设备正在连接 Wi-Fi…");}
        public void wifiConfigApplyFailed(Exception e){show("设备应用配置失败");}
        public void provisioningFailedFromDevice(ESPConstants.ProvisionFailureReason reason){show("Wi-Fi 连接失败："+reason+"；设备将尝试恢复旧配置");}
        public void deviceProvisioningSuccess(){show("Wi-Fi 配置成功。请返回首页确认 MQTT 设备数据更新");}
        public void onProvisioningFailed(Exception e){show("配网失败，设备将尝试恢复旧配置");}
    });}
}

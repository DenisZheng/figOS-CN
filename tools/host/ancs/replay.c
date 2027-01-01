// 回放固件的系统蓝牙接口、真实的 GAP/GATT 回调及 NVS 读写，不访问任何无线设备。
#include "fake.h"

static const struct ble_gatt_error ok = {0}, done = {BLE_HS_EDONE}, gone = {BLE_HS_ENOTCONN};
static const uint8_t social[] = {0,0,4,1,8,0,1,2}, call[] = {0,0,1,1,1,0,0,0};

static void event(struct ble_gap_event e) { gap(&e, gap_tag); }
static void display(bool on) { bt_frame(on, true); dispatch(NULL); }
static void connect_phone(void)
{
    assert(adv || dialing);
    adv = 0;
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT, .connect={7,0}});
    assert(bt_status().phase == BT_LINKING);
}

static void disconnect_phone(void)
{
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_DISCONNECT, .disconnect={peer,0x208}});
    display(screen_on);
}

static void encrypt(void)
{
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_ENC_CHANGE, .enc_change={7,0}});
}

static void compare(void)
{
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_PASSKEY_ACTION, .passkey={7,{BLE_SM_IOACT_NUMCMP,0}}});
    bt_frame(true,true);
    assert(prompt && dialog && bt_status().phase == BT_LINKING);
}

static void indicate(unsigned h, const uint8_t *p, size_t n)
{
    packet_t pkt = {p,n};
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_NOTIFY_RX, .notify_rx={7,h,h==3,&pkt}});
}

static void desc(unsigned value, unsigned cccd, unsigned mode)
{
    assert(from == value && to == cccd);
    struct ble_gatt_dsc d = {cccd,{.u.id = 0x2902}};
    descriptor(7, &ok, value, &d, ticket());
    descriptor(7, &done, value, NULL, ticket());
    assert(size == 2 && handle == cccd && bytes[0] == mode && !bytes[1]);
}
static void find_phone(bool published)
{
    assert(ancs_phase == DISCOVERY);
    service(7, &ok, &(struct ble_gatt_svc){1,4,{.u.id=0x1801}}, ticket());
    if (published) service(7,&ok,&(struct ble_gatt_svc){10,18,iphone_ancs},ticket());
    service(7, &done, NULL, ticket());
    assert(from == 1 && to == 4);
    characteristic(7,&ok,&(struct ble_gatt_chr){2,3,32,{.u.id=0x2a05}},ticket());
    characteristic(7,&done,NULL,ticket());
    desc(3,4,2);
    subscribed(7,&ok,NULL,ticket());
    if (!published) { assert(ancs_phase == WAIT_SERVICE); return; }
    assert(from == 10 && to == 18);
    characteristic(7,&ok,&(struct ble_gatt_chr){11,12,16,source},ticket());
    characteristic(7,&ok,&(struct ble_gatt_chr){14,15,8,control},ticket());
    characteristic(7,&ok,&(struct ble_gatt_chr){16,17,16,data},ticket());
    characteristic(7,&done,NULL,ticket());
    desc(17,18,1);
    subscribed(7,&ok,NULL,ticket());
    desc(12,13,1);
}
static void ready_phone(void)
{
    find_phone(true);
    subscribed(7,&ok,NULL,ticket());
    assert(bt_status().sync == BT_ALERTS_READY);
}
static void authorize(void)
{
    compare();
    alert.on_confirm(alert.ctx);
    dispatch(NULL);
    bt_frame(true,true);
    assert(confirms == 1 && !dialog && !scans);
    mine = other = (struct ble_store_value_sec){ .peer_addr = peer.peer_id_addr, .sc = 1, .authenticated = 1,
        .key_size = 16, .ltk_present = 1, .irk_present = 1, .ltk = {1}, .irk = {2} };
    local_id.irk[0] = 3;
    encrypt();
    if (!failed) assert(!scans && bt_status().connected && bt_status().paired && !bt_status().notify && saved);
}

static void pair(void)
{
    authorize();
    bt_notify(true);
    dispatch(NULL);
    assert(scans == 1 && bt_status().notify);
}

static void updated(uint16_t ci, int status)
{
    peer.conn_itvl = ci;
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONN_UPDATE,.conn_update={7,status}});
    dispatch(NULL);
}

static void lock_slow(void)
{
    pair(); ready_phone();
    display(false);
    assert(updates == 1 && desired == 60);
    updated(48,0);
    assert(interval == 48);
}

// 清空任务、连接和协议栈内存，唯一可恢复的蓝牙数据来自模拟 NVS。
static void reboot(void)
{
    iphone_detach();
    launched = online = reconnect = forgetting = dialing = outgoing = false;
    procedure = next_id = selected = request = 0;
    prompt = answer = digits = shown = session = head = tail = 0;
    error_code = adv = filter = searching = dialog = 0;
    deadline = timer.due = 0;
    conn = BLE_HS_CONN_HANDLE_NONE;
    owner = (ble_addr_t){0};
    mine = other = (struct ble_store_value_sec){0};
    local_id = (struct ble_store_value_local_irk){0};
    bt_init();
    bt_frame(true,true);
}

static void report(int type, int device, const char *name)
{
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_DISC,
        .disc={type,{{device},BLE_ADDR_PUBLIC},(const uint8_t *)name,(int)strlen(name)}});
}

static void scan_done(void)
{
    assert(searching == 10000 && !adv);
    searching = 0;
    event((struct ble_gap_event){.type=BLE_GAP_EVENT_DISC_COMPLETE});
    assert(bt_status().phase == BT_RESULTS);
}

static unsigned search(void)
{
    bt_scan();
    if (!online) synced();
    else dispatch(NULL);
    bt_device_t result;
    assert(!bt_nearby(0,&result));
    report(90,23,"not connectable");
    report(BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP,23,"no matching device");
    report(BLE_HCI_ADV_RPT_EVTYPE_ADV_IND,1,"");
    report(BLE_HCI_ADV_RPT_EVTYPE_ADV_IND,1,"");
    report(BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP,1,"Fig\n Sensor");
    report(BLE_HCI_ADV_RPT_EVTYPE_DIR_IND,2,"");
    scan_done();
    assert(bt_status().count==2 && bt_nearby(0,&result) && result.id && !strcmp(result.name,"Fig Sensor"));
    return result.id;
}

static void legacy(bool enabled)
{
    // v1 固定 63 字节，只读升级，旧开关状态决定通知偏好。
    saved = 63;
    memset(flash,0,sizeof flash);
    flash[0] = 1; flash[1] = enabled; flash[9] = 1;
    flash[15] = 3; flash[31] = 2; flash[47] = 1;
    reboot();
    assert(bt_status().paired && !bt_status().accessory && bt_status().enabled==enabled);
    assert(bt_status().notify==enabled && saved==63 && flash[0]==1);
    if (!enabled) { assert(!launched); bt_enable(true); }
    synced();
    assert(adv==BLE_HS_FOREVER && filter && mine.ltk[0]==1 && other.irk[0]==2 && local_id.irk[0]==3);
    connect_phone(); encrypt();
    assert(bt_status().connected && !confirms && scans==(int)enabled);
    bt_notify(!enabled); dispatch(NULL);
    assert(saved>63 && flash[0]==2 && bt_status().notify!=enabled);
    reboot(); synced();
    assert(bt_status().notify!=enabled && adv==BLE_HS_FOREVER);
}

static void radios(const char *name)
{
    if (!strcmp(name,"power")) {
        reboot(); assert(!launched && !adv && !searching && bt_status().phase==BT_IDLE);
        bt_enable(false); reboot(); assert(!launched && bt_status().phase==BT_OFF && !radio);
    } else if (!strcmp(name,"legacy-on")) legacy(true);
    else if (!strcmp(name,"legacy-off")) legacy(false);
    else if (!strcmp(name,"startup-cancel")) {
        bt_scan(); bt_frame(false,false); synced();
        assert(!adv && !searching && bt_status().phase==BT_IDLE);
        bt_scan(); dispatch(NULL); assert(!searching);
        bt_frame(true,true);
        bt_scan(); dispatch(NULL); assert(searching);
        bt_frame(true,false); dispatch(NULL);
        assert(!searching && bt_status().count==0 && bt_status().phase==BT_IDLE);
    } else if (!strcmp(name,"scan-stop")) {
        bt_scan(); synced();
        report(BLE_HCI_ADV_RPT_EVTYPE_ADV_IND,1,"Test");
        bt_enable(false); dispatch(NULL);
        assert(!searching && !bt_status().count && !radio);
        event((struct ble_gap_event){.type=BLE_GAP_EVENT_DISC_COMPLETE});
        assert(bt_status().phase==BT_OFF && !bt_status().enabled);
    } else if (!strcmp(name,"scan-limit")) {
        bt_scan(); synced();
        for (unsigned i=1; i<=32; i++) report(BLE_HCI_ADV_RPT_EVTYPE_ADV_IND,i,"\xff\x01Test\xe2\x80\xae");
        scan_done();
        bt_device_t result;
        assert(bt_status().count==BT_NEARBY_MAX && !bt_nearby(BT_NEARBY_MAX,&result));
        assert(bt_nearby(0,&result) && !strcmp(result.name,"Test"));
        bt_disconnect(); dispatch(NULL); assert(!bt_nearby(0,&result));
    } else if (!strcmp(name,"stale-id")) {
        unsigned stale = search();
        bt_disconnect(); dispatch(NULL);
        unsigned next = search();
        bt_connect(stale); dispatch(NULL);
        assert(!attempts && bt_status().phase==BT_RESULTS);
        bt_connect(next); dispatch(NULL);
        assert(attempts==1 && dial_addr.val[0]==1);
    } else {
        unsigned id = search();
        bt_connect(id); dispatch(NULL);
        assert(attempts==1 && !searching && dial_addr.val[0]==1);
        if (!strcmp(name,"accessory")) {
            connect_phone(); authorize();
            assert(bt_status().accessory && !strcmp(bt_status().name,"Fig Sensor"));
            bt_notify(true); bt_scan(); bt_pair(); dispatch(NULL);
            assert(!adv && !searching && !scans && !bt_status().notify);
            bt_disconnect(); dispatch(NULL); disconnect_phone();
            assert(attempts==1 && bt_status().phase==BT_IDLE && bt_status().paired);
            bt_connect(0); dispatch(NULL); assert(attempts==2 && filter);
            connect_phone(); encrypt(); display(false);
            assert(bt_status().connected && !scans && !updates);
            reboot(); synced();
            assert(attempts==3 && filter && bt_status().accessory && !strcmp(bt_status().name,"Fig Sensor"));
            connect_phone(); encrypt(); assert(!scans && bt_status().connected);
            bt_forget(); dispatch(NULL); disconnect_phone();
            assert(!bt_status().paired && bt_status().enabled && !saved && !filter);
        } else if (!strcmp(name,"central-timeout")) {
            event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT,.connect={65535,BLE_HS_ETIMEOUT}});
            assert(bt_status().phase==BT_FAILED && !saved && attempts==1);
        } else if (!strcmp(name,"cancel-connect") || !strcmp(name,"cancel-race")) {
            bt_enable(false); dispatch(NULL);
            assert(cancels==1 && bt_status().phase==BT_STOPPING);
            if (!strcmp(name,"cancel-race")) {
                event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT,.connect={7,0}});
                assert(disconnects==1 && !prompt);
                disconnect_phone();
            } else event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT,.connect={65535,BLE_HS_EAPP}});
            assert(bt_status().phase==BT_OFF && !radio && !saved);
        } else assert(0);
    }
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    bt_init();
    assert(!launches && !adv && bt_status().phase==BT_OFF);
    bt_frame(true,true);
    bt_pair(); bt_scan(); bt_connect(0);
    assert(!launches && !adv && !searching);
    bt_enable(true);
    assert(!launches && !adv && !searching && bt_status().phase==BT_IDLE && radio==1);
    if (!strncmp(argv[1],"bt-",3)) {
        radios(argv[1]+3);
        printf("PASS: %s\n",argv[1]);
        return 0;
    }
    bt_pair();
    assert(launches==1 && !adv);
    synced();
    assert(adv==120000 && !filter && bt_status().phase==BT_PAIRING);
    if (!strcmp(argv[1],"expired")) {
        adv=0;
        event((struct ble_gap_event){.type=BLE_GAP_EVENT_ADV_COMPLETE,.adv_complete={BLE_HS_ETIMEOUT}});
        assert(!adv && !saved && !error_code && bt_status().phase==BT_IDLE && bt_status().enabled);
        bt_pair(); dispatch(NULL);
        assert(adv==120000 && launches==1);
        adv=0;
        event((struct ble_gap_event){.type=BLE_GAP_EVENT_ADV_COMPLETE,.adv_complete={-1}});
        assert(bt_status().phase==BT_FAILED && error_code==-1);
        puts("PASS: expired");
        return 0;
    }
    if (!strcmp(argv[1],"cancel")) {
        bt_frame(true,false); dispatch(NULL);
        assert(!saved && !adv && bt_status().phase==BT_IDLE);
        bt_frame(true,true); bt_pair(); dispatch(NULL);
        assert(adv==120000 && launches==1);
        display(false); assert(!adv && !saved && bt_status().enabled);
        puts("PASS: cancel");
        return 0;
    }
    connect_phone();
    indicate(12,call,8); assert(!scans && !nwrite && !tail);
    if (!strcmp(argv[1],"decline")) {
        compare(); alert.on_dismiss(alert.ctx); dispatch(NULL); disconnect_phone();
        assert(!scans && !confirms && !dialog && !adv && !saved);
    } else if (!strcmp(argv[1],"timeout")) {
        compare(); now=deadline; timed_out(NULL); disconnect_phone();
        assert(!scans && !confirms && !dialog && !adv && !saved);
    } else if (!strcmp(argv[1],"unconfirmed")) {
        encrypt(); assert(!scans && disconnects==1 && !saved);
    } else if (!strcmp(argv[1],"unauthenticated")) {
        compare(); alert.on_confirm(alert.ctx); dispatch(NULL);
        peer.sec_state.authenticated=0; encrypt();
        assert(!scans && disconnects==1 && !saved);
    } else if (!strcmp(argv[1],"permission")) {
        pair(); find_phone(true);
        subscribed(7,&(struct ble_gatt_error){BLE_HS_ATT_ERR(8)},NULL,ticket());
        assert(bt_status().connected && bt_status().sync==BT_ALERTS_ERROR && !delivered);
    } else if (!strcmp(argv[1],"interrupted")) {
        pair(); ready_phone(); indicate(12,social,8);
        assert(g.filter.active);
        sent(7,&gone,NULL,ticket()); disconnect_phone();
        assert(adv==BLE_HS_FOREVER && bt_status().paired);
        connect_phone(); encrypt();
        service(7,&gone,NULL,ticket()); disconnect_phone();
        assert(adv==BLE_HS_FOREVER);
        connect_phone(); encrypt(); find_phone(true);
        subscribed(7,&gone,NULL,ticket()); disconnect_phone();
        assert(adv==BLE_HS_FOREVER);
        connect_phone(); encrypt(); ready_phone();
        assert(links==4 && drops==3 && confirms==1 && !g.filter.count && !delivered);
    } else if (!strcmp(argv[1],"default")) {
        pair(); ready_phone();
        assert(!updates);
        display(false);
        assert(updates == 1 && desired == 60);
        updated(48, 0);
        for (int i=0; i<5; i++) {
            display(true);
            indicate(12,call,8); bt_frame(true,true);
            display(false);
        }
        assert(updates == 1 && interval == 48 && delivered == 1);
    } else if (!strcmp(argv[1],"drift")) {
        lock_slow(); updated(24, 0);
        now += 60000000; dispatch(NULL);
        assert(updates == 1 && interval == 24);
        display(true); display(false);
        assert(updates == 1);

    } else if (!strcmp(argv[1],"already")) {
        peer.conn_itvl = 60;
        pair(); display(false); ready_phone();
        assert(!updates && interval == 60);
        updated(24, 0); display(true); display(false);
        assert(!updates);
        disconnect_phone(); peer.conn_latency = 3;
        connect_phone(); encrypt(); ready_phone();
        assert(!updates && bt_status().sync == BT_ALERTS_READY);
    } else if (!strcmp(argv[1],"reject")) {
        pair(); ready_phone();
        display(false); updated(24, 0x23b);
        assert(updates == 1);
        display(true); display(false);
        assert(updates == 1 && !disconnects && bt_status().sync == BT_ALERTS_READY);
        disconnect_phone(); immediate = BLE_HS_EALREADY;
        connect_phone(); encrypt(); ready_phone();
        assert(updates == 2);
        dispatch(NULL); assert(updates == 2 && !disconnects && bt_status().sync == BT_ALERTS_READY);
    } else if (!strcmp(argv[1],"missing")) {
        pair(); ready_phone();
        display(false); assert(updates == 1);
        now += 60000000; dispatch(NULL);
        display(true); display(false);
        indicate(12,call,8); bt_frame(true,true);
        assert(updates == 1 && !disconnects && delivered == 1 && bt_status().sync == BT_ALERTS_READY);
    } else if (!strcmp(argv[1],"stale")) {
        lock_slow(); updated(24, 0);
        uint8_t change[] = {1,0,0xff,0xff};
        indicate(3,change,4); ready_phone(); assert(updates == 1);
        disconnect_phone(); connect_phone(); encrypt(); ready_phone();
        assert(updates == 2 && confirms == 1);
        updated(48, 0); assert(interval == 48);

    } else if (!strcmp(argv[1],"early-drop")) {
        pair(); disconnect_phone();
        adv=posted=0;
        event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT,.connect={7,1}});
        assert(!adv && posted);
        dispatch(NULL); assert(adv==BLE_HS_FOREVER && filter);
        adv=0;
        bt_enable(false); dispatch(NULL);
        event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT,.connect={7,1}});
        dispatch(NULL);
        assert(!adv && !bt_status().enabled && bt_status().paired && request==NONE);
    } else if (!strcmp(argv[1],"offline")) {
        pair(); launch_failed=1; reboot();
        assert(!online && bt_status().phase==BT_FAILED && bt_status().enabled);
        bt_enable(false);
        assert(!bt_status().enabled && request==NONE);
        launch_failed=0; reboot();
        assert(!online && bt_status().paired && !bt_status().enabled && bt_status().phase==BT_OFF);
        bt_enable(true); synced();
        assert(adv==BLE_HS_FOREVER && filter && bt_status().enabled);
        bt_forget(); dispatch(NULL);
        assert(!bt_status().paired && !saved && !adv);
    } else if (!strcmp(argv[1],"restore")) {
        pair(); ready_phone(); reboot();
        assert(launches==2 && bt_status().paired && bt_status().phase==BT_STARTING);
        assert(local_id.irk[0]==3 && other.irk[0]==2 && mine.ltk[0]==1 && mine.sc && mine.authenticated);
        synced(); assert(adv==BLE_HS_FOREVER && filter && !prompt);
        connect_phone(); encrypt(); ready_phone();
        assert(confirms==1 && links==2);
        indicate(12,call,8);
        bt_enable(false); dispatch(NULL); disconnect_phone();
        assert(!delivered && bt_status().paired && !adv && !bt_status().enabled && bt_status().notify);
        reboot();
        assert(launches==2 && bt_status().paired && !adv && !bt_status().enabled);
        bt_enable(true); synced();
        assert(adv==BLE_HS_FOREVER && filter && bt_status().enabled);
        bt_forget(); dispatch(NULL);
        assert(!adv && !bt_status().paired && !filter && !saved && !mine.ltk_present && erased==1);
        reboot(); assert(!bt_status().paired && bt_status().enabled && !adv && launches==3);
    } else if (!strcmp(argv[1],"forgotten")) {
        pair(); ready_phone(); bt_forget(); dispatch(NULL);
        assert(bt_status().phase==BT_STOPPING && !erased);
        disconnect_phone();
        assert(erased==1 && !bt_status().paired && !adv && !saved);
        bt_pair(); dispatch(NULL); assert(adv==120000 && !filter);
    } else if (!strcmp(argv[1],"off-forget")) {
        pair(); bt_enable(false); dispatch(NULL); disconnect_phone();
        reboot(); bt_forget();
        assert(!saved && !bt_status().paired && !adv && launches==1 && !radio);
    } else if (!strcmp(argv[1],"failed-save")) {
        failed=1; authorize(); disconnect_phone();
        assert(bt_status().phase==BT_STORAGE && !saved && !bt_status().paired && !scans && !adv);
    } else if (!strcmp(argv[1],"failed-forget")) {
        pair(); failed=1; bt_forget(); dispatch(NULL); disconnect_phone();
        assert(bt_status().phase==BT_STORAGE && saved && bt_status().paired && !adv);
        failed=0; bt_forget(); dispatch(NULL);
        assert(bt_status().phase==BT_IDLE && !bt_status().paired && erased && !saved);
    } else if (!strcmp(argv[1],"corrupt")) {
        pair(); flash[0]++; reboot();
        assert(bt_status().phase==BT_STORAGE && launches==1 && !adv);
        bt_enable(true); assert(!adv && saved);
        bt_forget(); assert(!saved && !bt_status().paired && bt_status().phase==BT_OFF);
    } else if (!strcmp(argv[1],"stranger")) {
        pair(); disconnect_phone();
        peer.peer_id_addr.val[0]++;
        adv=0;
        event((struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT,.connect={7,0}});
        assert(bt_status().phase==BT_STOPPING && !prompt && scans==1);
        disconnect_phone(); assert(!adv && bt_status().paired && filter);
    } else if (!strcmp(argv[1],"late")) {
        compare(); bt_frame(false,true); alert.on_confirm(alert.ctx);
        dispatch(NULL); disconnect_phone();
        assert(!confirms && !dialog && !bt_status().paired && !adv);
    } else if (!strcmp(argv[1],"timeout-data")) {
        pair(); ready_phone(); indicate(12,social,8);
        assert(deadline==5000000 && timer.due==deadline);
        display(false);
        assert(updates==1 && timer.due==5000000);
        now=deadline; timed_out(NULL);
        assert(bt_status().connected && bt_status().sync==BT_ALERTS_ERROR && !disconnects);
    } else if (!strcmp(argv[1],"toggle")) {
        authorize();
        indicate(12,call,8); display(true);
        assert(!scans && !nwrite && !delivered);
        bt_notify(true); dispatch(NULL); ready_phone();
        indicate(12,call,8);
        void *old=ticket();
        bt_notify(false); display(true);
        assert(!delivered && bt_status().connected && !bt_status().notify && !disconnects);
        assert(handle==13 && !bytes[0] && !bytes[1]);
        indicate(12,social,8); sent(7,&ok,NULL,old);
        bt_notify(true); dispatch(NULL);
        muted(7,&ok,NULL,ticket()); assert(handle==18 && !bytes[0]);
        muted(7,&ok,NULL,ticket()); assert(handle==4 && !bytes[0]);
        muted(7,&ok,NULL,ticket()); ready_phone();
        indicate(12,call,8); display(true);
        assert(delivered==1 && bt_status().notify && !disconnects);
        bt_disconnect(); dispatch(NULL); disconnect_phone();
        assert(!adv && bt_status().enabled && bt_status().paired && bt_status().notify);
        bt_connect(0); dispatch(NULL); assert(adv==BLE_HS_FOREVER);
        connect_phone(); encrypt(); ready_phone();
        assert(confirms==1 && bt_status().sync==BT_ALERTS_READY);
    } else if (!strcmp(argv[1],"session")) {
        pair(); find_phone(false);
        uint8_t change[] = {1,0,0xff,0xff};
        indicate(3,change,4); assert(scans==2);
        ready_phone();
        display(false); assert(desired==60 && updates==1);
        display(true); assert(updates==1);
        updated(60,0); assert(updates==1 && desired==60);
        int writes=nwrite;
        indicate(12,call,8); display(true);
        assert(!strcmp(last_label,"Incoming call") && nwrite==writes);
        indicate(12,social,8);
        uint8_t wanted[] = {0,8,0,1,2,0};
        assert(handle==15 && size==6 && !memcmp(bytes,wanted,6));
        uint8_t response[] = {0,8,0,1,2,0,15,0,'c','o','m','.','t','e','n','c','e','n','t','.','x','i','n'};
        sent(7,&ok,NULL,ticket());
        indicate(17,response,20); indicate(17,response+20,3); display(true);
        assert(delivered==2 && !strcmp(last_label,"New WeChat message"));
        void *prev=ticket();
        disconnect_phone(); assert(adv==BLE_HS_FOREVER);
        connect_phone(); encrypt(); ready_phone();
        sent(7,&gone,NULL,prev); assert(bt_status().sync==BT_ALERTS_READY);
        assert(gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_REPEAT_PAIRING},gap_tag)==BLE_GAP_REPEAT_PAIRING_IGNORE);
        indicate(12,call,8); display(true);
        assert(delivered==3 && !strcmp(last_label,"Incoming call") && confirms==1);
        disconnect_phone(); connect_phone(); peer.peer_id_addr.val[0]++;
        encrypt(); assert(bt_status().phase==BT_STOPPING && scans==3);
        disconnect_phone(); assert(!adv && bt_status().paired);
        bt_enable(false); dispatch(NULL); assert(bt_status().phase==BT_OFF && !adv);
    } else return 2;
    printf("PASS: %s\n",argv[1]);
}

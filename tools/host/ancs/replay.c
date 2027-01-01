#include "fake.h"

static const struct ble_gatt_error ok = {0}, done = {BLE_HS_EDONE}, gone = {BLE_HS_ENOTCONN};
static void connect_phone(void)
{
    assert(state == ADVERTISING);
    adv = 0;
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT, .connect={7,0}}, NULL);
    assert(state == SECURING);
}
static void disconnect_phone(void)
{
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_DISCONNECT, .disconnect={peer,0x208}}, NULL);
    iphone_frame(screen_on,true);
}
static void encrypt(void)
{
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_ENC_CHANGE, .enc_change={7,0}}, NULL);
}
static void compare(void)
{
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_PASSKEY_ACTION, .passkey={7,{BLE_SM_IOACT_NUMCMP,0}}}, NULL);
    iphone_frame(true,true);
    assert(prompt && dialog && state == CONFIRM);
}
static void indicate(unsigned h, const uint8_t *p, size_t n)
{
    packet_t pkt = {p,n};
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_NOTIFY_RX, .notify_rx={7,h,h==3,&pkt}}, NULL);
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
    assert(state == DISCOVERY);
    service(7, &ok, &(struct ble_gatt_svc){1,4,{.u.id=0x1801}}, ticket());
    if (published) service(7,&ok,&(struct ble_gatt_svc){10,18,ancs},ticket());
    service(7, &done, NULL, ticket());
    assert(from == 1 && to == 4);
    characteristic(7,&ok,&(struct ble_gatt_chr){2,3,32,{.u.id=0x2a05}},ticket());
    characteristic(7,&done,NULL,ticket());
    desc(3,4,2);
    subscribed(7,&ok,NULL,ticket());
    if (!published) { assert(state == WAIT_SERVICE); return; }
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
    assert(state == READY);
}
static void pair(void)
{
    compare();
    view.on_confirm(view.ctx);
    dispatch(NULL);
    iphone_frame(true,true);
    assert(confirms == 1 && !dialog && !scans);
    mine = other = (struct ble_store_value_sec){ .peer_addr = peer.peer_id_addr, .sc = 1, .authenticated = 1,
        .key_size = 16, .ltk_present = 1, .irk_present = 1, .ltk = {1}, .irk = {2} };
    local_id.irk[0] = 3;
    encrypt();
    if (!failed) assert(scans == 1 && bound && saved);
}


static void updated(uint16_t ci, int status)
{
    peer.conn_itvl = ci;
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_CONN_UPDATE,.conn_update={7,status}},NULL);
    dispatch(NULL);
}

static void lock_slow(void)
{
    pair(); ready_phone();
    screen(false); dispatch(NULL);
    assert(updates == 1 && desired == 60);
    updated(48, 0);
    assert(interval == 48);
}


// 重启时只保留模拟 NVS。
static void reboot(void)
{
    state = OFF;
    online = restart = stopping = bound = saved_on = storage_error = false;
    request = NONE;
    error_code = adv = filter = 0;
    conn = BLE_HS_CONN_HANDLE_NONE;
    mine = other = (struct ble_store_value_sec){0};
    local_id = (struct ble_store_value_local_irk){0};
    iphone_init();
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    iphone_init();
    assert(!launches && !adv && iphone_status().phase == PHONE_OFF);
    iphone_enable(true);
    assert(launches == 1 && !adv);
    synced();
    assert(adv == 120000 && !filter && iphone_status().phase == PHONE_PAIR);
    if (!strcmp(argv[1], "expired")) {
        adv = 0;
        gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_ADV_COMPLETE, .adv_complete={BLE_HS_ETIMEOUT}}, NULL);
        assert(!adv && !bound && !saved && !error_code && iphone_status().phase == PHONE_OFF);
        iphone_enable(true); dispatch(NULL);
        assert(adv == 120000 && launches == 1);
        adv = 0;
        gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_ADV_COMPLETE, .adv_complete={-1}}, NULL);
        assert(iphone_status().phase == PHONE_FAILED && error_code == -1);
        puts("PASS: expired");
        return 0;
    }
    if (!strcmp(argv[1], "cancel")) {
        iphone_frame(true, false);
        dispatch(NULL);
        assert(!saved && !adv && state == STOPPED);
        iphone_enable(true);
        dispatch(NULL);
        assert(adv == 120000 && launches == 1);
        iphone_frame(false, true);
        dispatch(NULL);
        assert(!adv && !saved);
        puts("PASS: cancel");
        return 0;
    }
    connect_phone();
    const uint8_t social[] = {0,0,4,1,8,0,1,2}, call[] = {0,0,1,1,1,0,0,0};
    indicate(12,call,8);
    assert(!scans && !nwrite && !tail);
    if (!strcmp(argv[1],"decline")) {
        compare(); view.on_dismiss(view.ctx); dispatch(NULL); disconnect_phone();
        assert(stopping && !scans && !confirms && !dialog && !adv);
    } else if (!strcmp(argv[1],"timeout")) {
        compare(); now = deadline; timed_out(NULL); dispatch(NULL); disconnect_phone();
        assert(stopping && !scans && !confirms && !dialog && !adv);
    } else if (!strcmp(argv[1],"unconfirmed")) {
        encrypt(); assert(stopping && !scans && disconnects == 1);
    } else if (!strcmp(argv[1],"unauthenticated")) {
        compare(); view.on_confirm(view.ctx); dispatch(NULL);
        peer.sec_state.authenticated = 0; encrypt(); assert(stopping && !scans && disconnects == 1);
    } else if (!strcmp(argv[1],"permission")) {
        pair(); find_phone(true);
        subscribed(7,&(struct ble_gatt_error){BLE_HS_ATT_ERR(8)},NULL,ticket());
        disconnect_phone(); assert(stopping && !adv && !delivered);
    } else if (!strcmp(argv[1],"interrupted")) {
        pair(); ready_phone(); indicate(12,social,8);
        assert(g.filter.active);
        sent(7,&gone,NULL,ticket());
        assert(bound && !stopping);
        disconnect_phone();
        assert(state == ADVERTISING && adv == BLE_HS_FOREVER && !stopping);
        connect_phone(); encrypt();
        service(7,&gone,NULL,ticket());
        disconnect_phone();
        assert(adv == BLE_HS_FOREVER && !stopping);
        connect_phone(); encrypt(); find_phone(true);
        subscribed(7,&gone,NULL,ticket());
        disconnect_phone();
        assert(adv == BLE_HS_FOREVER && !stopping);
        connect_phone(); encrypt(); ready_phone();
        assert(links == 4 && drops == 3 && confirms == 1 && !g.filter.count && !delivered);
    } else if (!strcmp(argv[1],"default")) {
        pair(); ready_phone();
        assert(!updates);
        screen(false); dispatch(NULL);
        assert(updates == 1 && desired == 60);
        updated(48, 0);
        for (int i=0; i<5; i++) {
            screen(true); dispatch(NULL);
            indicate(12,call,8); iphone_frame(true,true);
            screen(false); dispatch(NULL);
        }
        assert(updates == 1 && interval == 48 && delivered == 1);
    } else if (!strcmp(argv[1],"drift")) {
        lock_slow(); updated(24, 0);
        now += 60000000; dispatch(NULL);
        assert(updates == 1 && interval == 24);
        screen(true); dispatch(NULL); screen(false); dispatch(NULL);
        assert(updates == 1);

    } else if (!strcmp(argv[1],"already")) {
        peer.conn_itvl = 60;
        pair(); screen(false); ready_phone();
        assert(!updates && interval == 60);
        updated(24, 0); screen(true); dispatch(NULL); screen(false); dispatch(NULL);
        assert(!updates);
        disconnect_phone(); peer.conn_latency = 3;
        connect_phone(); encrypt(); ready_phone();
        assert(!updates && state == READY);
    } else if (!strcmp(argv[1],"reject")) {
        pair(); ready_phone();
        screen(false); dispatch(NULL); updated(24, 0x23b);
        assert(updates == 1);
        screen(true); dispatch(NULL); screen(false); dispatch(NULL);
        assert(updates == 1 && !disconnects && state == READY);
        disconnect_phone(); immediate = BLE_HS_EALREADY;
        connect_phone(); encrypt(); ready_phone();
        assert(updates == 2);
        dispatch(NULL); assert(updates == 2 && !disconnects && state == READY);
    } else if (!strcmp(argv[1],"missing")) {
        pair(); ready_phone();
        screen(false); dispatch(NULL); assert(updates == 1);
        now += 60000000; dispatch(NULL);
        screen(true); dispatch(NULL); screen(false); dispatch(NULL);
        indicate(12,call,8); iphone_frame(true,true);
        assert(updates == 1 && !disconnects && delivered == 1 && state == READY);
    } else if (!strcmp(argv[1],"stale")) {
        lock_slow(); updated(24, 0);
        uint8_t change[] = {1,0,0xff,0xff};
        indicate(3,change,4); ready_phone(); assert(updates == 1);
        disconnect_phone(); connect_phone(); encrypt(); ready_phone();
        assert(updates == 2 && confirms == 1);
        updated(48, 0); assert(interval == 48);

    } else if (!strcmp(argv[1], "early-drop")) {
        pair(); disconnect_phone();
        adv = posted = 0;
        gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT, .connect={7,1}}, NULL);
        assert(!adv && posted && !stopping);
        dispatch(NULL);
        assert(adv == BLE_HS_FOREVER && filter);
        adv = 0;
        iphone_enable(false); dispatch(NULL);
        gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT, .connect={7,1}}, NULL);
        dispatch(NULL);
        assert(!adv && stopping && !saved_on && bound && request == NONE);
    } else if (!strcmp(argv[1], "offline")) {
        pair(); launch_failed = 1; reboot();
        assert(!online && bound && saved_on && state == STOPPED);
        iphone_enable(false);
        assert(!saved_on && request == NONE && bond_load(false) == BOND_DISABLED);
        launch_failed = 0; reboot();
        assert(!online && bound && !saved_on && state == OFF);
        iphone_enable(true); synced();
        assert(adv == BLE_HS_FOREVER && filter && saved_on);
        iphone_forget(); dispatch(NULL);
        assert(!bound && !saved && !adv);
    } else if (!strcmp(argv[1], "restore")) {
        pair(); ready_phone();
        reboot();
        assert(launches == 2 && bound && state == STARTING);
        assert(local_id.irk[0] == 3 && other.irk[0] == 2 && mine.ltk[0] == 1 && mine.sc && mine.authenticated);
        synced();
        assert(adv == BLE_HS_FOREVER && filter && !prompt);
        connect_phone(); encrypt(); ready_phone();
        assert(confirms == 1 && links == 2);
        indicate(12,call,8);
        iphone_enable(false); dispatch(NULL); disconnect_phone();
        assert(!delivered && bound && !adv && bond_load(false) == BOND_DISABLED);
        reboot();
        assert(launches == 2 && bound && !adv);
        iphone_enable(true); synced();
        assert(adv == BLE_HS_FOREVER && filter && bond_load(false) == BOND_ENABLED);
        iphone_forget(); dispatch(NULL);
        assert(!adv && !bound && !filter && !saved && !mine.ltk_present && erased == 1);
        reboot(); assert(!bound && !adv && launches == 3);
    } else if (!strcmp(argv[1], "forgotten")) {
        pair(); ready_phone(); iphone_forget(); dispatch(NULL);
        assert(state == CLOSING && !erased);
        disconnect_phone();
        assert(erased == 1 && !bound && !adv && !saved);
        iphone_enable(true); dispatch(NULL); assert(adv == 120000 && !filter);
    } else if (!strcmp(argv[1], "off-forget")) {
        pair(); iphone_enable(false); dispatch(NULL); disconnect_phone();
        reboot(); iphone_forget();
        assert(!saved && !bound && !adv && launches == 1);
    } else if (!strcmp(argv[1], "failed-save")) {
        failed = 1; pair(); disconnect_phone();
        assert(storage_error && !saved && !bound && !scans && !adv);
    } else if (!strcmp(argv[1], "failed-forget")) {
        pair(); failed = 1; iphone_forget(); dispatch(NULL); disconnect_phone();
        assert(storage_error && saved && bound && !adv);
        failed = 0; iphone_forget(); dispatch(NULL);
        assert(!storage_error && !bound && erased && !saved);
    } else if (!strcmp(argv[1], "corrupt")) {
        pair(); flash[0]++; reboot();
        assert(iphone_status().phase == PHONE_STORAGE && launches == 1 && !adv);
        iphone_enable(true); assert(!adv && saved);
        iphone_forget(); assert(!saved && !bound && !storage_error);
    } else if (!strcmp(argv[1], "stranger")) {
        pair(); disconnect_phone();
        peer.peer_id_addr.val[0]++;
        adv = 0;
        gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT, .connect={7,0}}, NULL);
        assert(state == CLOSING && !prompt && scans == 1);
        disconnect_phone(); assert(adv == BLE_HS_FOREVER && filter);
    } else if (!strcmp(argv[1], "late")) {
        compare(); iphone_frame(false,true); view.on_confirm(view.ctx);
        dispatch(NULL); disconnect_phone();
        assert(!confirms && !dialog && !bound && !adv);
    } else if (!strcmp(argv[1], "timeout-data")) {
        pair(); ready_phone(); indicate(12,social,8);
        assert(deadline == 5000000 && timer.due == deadline);
        screen(false); dispatch(NULL);
        assert(updates == 1 && timer.due == 5000000);
        now = deadline; timed_out(NULL);
        assert(state == CLOSING && !stopping && !deadline);
        disconnect_phone(); assert(state == ADVERTISING);
    } else if (!strcmp(argv[1],"session")) {
        pair(); find_phone(false);
        uint8_t change[] = {1,0,0xff,0xff};
        indicate(3,change,4); assert(scans == 2);
        ready_phone();
        screen(false); dispatch(NULL); assert(desired == 60 && updates == 1);
        screen(true); dispatch(NULL); assert(updates == 1);
        peer.conn_itvl = 60;
        gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_CONN_UPDATE,.conn_update={7,0}},NULL);
        assert(updates == 1 && desired == 60);
        int writes = nwrite;
        indicate(12,call,8); iphone_frame(true,true); assert(!strcmp(last_label,"Incoming call") && nwrite == writes);
        indicate(12,social,8);
        uint8_t wanted[] = {0,8,0,1,2,0};
        assert(handle == 15 && size == 6 && !memcmp(bytes,wanted,6));
        uint8_t response[] = {0,8,0,1,2,0,15,0,'c','o','m','.','t','e','n','c','e','n','t','.','x','i','n'};
        sent(7,&ok,NULL,ticket());
        indicate(17,response,20); indicate(17,response+20,3); iphone_frame(true,true);
        assert(delivered == 2 && !strcmp(last_label,"New WeChat message"));
        void *prev = ticket();
        disconnect_phone(); assert(adv == BLE_HS_FOREVER);
        connect_phone(); encrypt(); ready_phone();
        sent(7,&gone,NULL,prev); assert(state == READY);
        assert(gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_REPEAT_PAIRING},NULL) == BLE_GAP_REPEAT_PAIRING_IGNORE);
        indicate(12,call,8); iphone_frame(true,true);
        assert(delivered == 3 && !strcmp(last_label,"Incoming call") && confirms == 1);
        disconnect_phone(); connect_phone(); peer.peer_id_addr.val[0]++;
        encrypt(); assert(state == CLOSING && !stopping && scans == 3);
        disconnect_phone(); assert(state == ADVERTISING);
        iphone_enable(false); dispatch(NULL); assert(state == STOPPED && !adv);
    } else return 2;
    printf("PASS: %s\n", argv[1]);
}

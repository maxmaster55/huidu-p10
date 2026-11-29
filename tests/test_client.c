/* hd_client tests against an in-process fake card behind an hd_transport_t,
 * with fault injection (drops, bad checksum, busy/checksum-error status). */
#include "fake_card.h"


int main(void)
{
    hd_client_t c;
    hd_device_t devs[4];
    hd_params_t p;

    printf("  init validation\n");
    {
        hd_transport_t t = {0};
        CHECK_EQ(hd_client_init(&c, &t, TX, sizeof TX, RX, sizeof RX, 0), HD_ERR_ARG);
        setup(&c);
        CHECK_EQ(hd_client_init(&c, &(hd_transport_t){&F, f_send, f_recv, f_peer, f_now, NULL}, TX, sizeof TX, RX, 100, 0), HD_ERR_BUF);
        setup(&c);
    }

    printf("  simple commands\n");
    CHECK_EQ(hd_set_brightness(&c, 50), HD_OK);
    CHECK_EQ(F.last_cmd, HD_CMD_SET_LUMINANCE);
    CHECK_EQ(F.last_plen, 15);
    CHECK_EQ(F.last_payload[3], 25);
    CHECK_MEM(F.last_guid, GUID, 16);
    CHECK_EQ(hd_screen_power(&c, 0), HD_OK);
    CHECK_EQ(F.last_cmd, HD_CMD_SET_SPECIFIED_PARAM);
    CHECK_EQ(F.last_payload[8], 1);
    CHECK_EQ(hd_set_time(&c, 1795953600u), HD_OK);
    CHECK_EQ(F.last_cmd, HD_CMD_SET_TIME);

    printf("  retry after dropped request\n");
    F.sent = 0; F.drop_next = 2;
    CHECK_EQ(hd_screen_power(&c, 1), HD_OK);
    CHECK_EQ(F.sent, 3);

    printf("  gives up after all retries\n");
    F.sent = 0; F.drop_next = 100;
    CHECK_EQ(hd_screen_power(&c, 1), HD_ERR_TIMEOUT);
    CHECK_EQ(F.sent, c.retries);

    printf("  bad checksum reply is ignored then retried\n");
    F.drop_next = 0; F.corrupt_next = 1;
    CHECK_EQ(hd_set_brightness(&c, 10), HD_OK);

    printf("  device checksum-error status triggers resend\n");
    F.sent = 0; F.status_next = HD_STATUS_CHECKSUM_ERROR; F.status_times = 1;
    CHECK_EQ(hd_set_brightness(&c, 10), HD_OK);
    CHECK_EQ(F.sent, 2);

    printf("  other device status is an error\n");
    F.status_next = 3; F.status_times = 1;
    CHECK_EQ(hd_set_brightness(&c, 10), HD_ERR_DEVICE);
    CHECK_EQ(c.last_status, 3);

    printf("  discovery + info\n");
    memset(c.guid, 0, 16);
    CHECK_EQ(hd_discover(&c, devs, 4, 500), 1);
    CHECK_MEM(devs[0].guid, GUID, 16);
    CHECK_EQ(devs[0].ip[3], 1);
    CHECK_EQ(F.last_cmd, HD_CMD_GET_PARAMETERS);
    CHECK(devs[0].params.present & HD_P_SIZE);
    CHECK_EQ(devs[0].params.width, 64);
    CHECK_EQ(devs[0].params.height, 16);
    CHECK_EQ(hd_client_select(&c, &devs[0]), HD_OK);
    CHECK_EQ(F.peer[2], 4);
    CHECK_MEM(c.guid, GUID, 16);
    CHECK_EQ(hd_get_info(&c, &p), HD_OK);
    CHECK_EQ(p.width, 64);

    HD_TEST_DONE();
}

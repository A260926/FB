/**
 * @file
 * @brief Unit tests for handler_read_property_multiple_ack decoder paths
 * @copyright SPDX-License-Identifier: MIT
 */
#include <stdlib.h>
#include <string.h>
#include <zephyr/ztest.h>
#include <bacnet/bacdcode.h>
#include <bacnet/bacstr.h>
#include <bacnet/rp.h>
#include <bacnet/rpm.h>
#include <bacnet/basic/service/h_rpm_a.h>

#if defined(CONFIG_ZTEST_NEW_API)
ZTEST(h_rpm_a_tests, testMalformedTag4PayloadReturnsError)
#else
static void testMalformedTag4PayloadReturnsError(void)
#endif
{
    uint8_t service_request[480] = { 0 };
    uint8_t value_buffer[16] = { 0 };
    BACNET_RPM_DATA rpmdata = { 0 };
    BACNET_READ_ACCESS_DATA *read_access_data = NULL;
    int len = 0;
    int value_len = 0;
    int test_len = 0;

    rpmdata.object_type = OBJECT_DEVICE;
    rpmdata.object_instance = 123;
    len += rpm_ack_encode_apdu_object_begin(&service_request[len], &rpmdata);
    len += rpm_ack_encode_apdu_object_property(
        &service_request[len], PROP_OBJECT_LIST, BACNET_ARRAY_ALL);

    len += encode_opening_tag(&service_request[len], 4);

    value_len = encode_application_object_id(
        &value_buffer[0], OBJECT_DEVICE, rpmdata.object_instance);
    zassert_true(value_len > 0, NULL);
    memcpy(&service_request[len], &value_buffer[0], (size_t)value_len);
    len += value_len;

    /* Truncated second value in same tag-4 payload to force partial decode. */
    value_len = encode_application_real(&value_buffer[0], 1.0f);
    zassert_true(value_len >= 5, NULL);
    memcpy(&service_request[len], &value_buffer[0], 2);
    len += 2;

    len += encode_closing_tag(&service_request[len], 4);
    len += rpm_ack_encode_apdu_object_end(&service_request[len]);

    read_access_data = calloc(1, sizeof(BACNET_READ_ACCESS_DATA));
    zassert_not_null(read_access_data, NULL);

    test_len =
        rpm_ack_decode_service_request(service_request, len, read_access_data);
    zassert_equal(
        test_len, BACNET_STATUS_ERROR,
        "rpm_ack_decode_service_request returned %d, expected %d", test_len,
        BACNET_STATUS_ERROR);

    while (read_access_data) {
        read_access_data = rpm_data_free(read_access_data);
    }
}

#if defined(CONFIG_ZTEST_NEW_API)
ZTEST(h_rpm_a_tests, testCrossedTagsRejectWholeAck)
#else
static void testCrossedTagsRejectWholeAck(void)
#endif
{
    uint8_t apdu[512] = { 0 };
    int len = 0;
    int test_len = 0;
    BACNET_RPM_DATA rpmdata = { 0 };
    BACNET_READ_ACCESS_DATA *read_access_data = NULL;
    /* open 0, open 1, value, close 0 then close 1: crossed closure */
    const uint8_t crossed[] = { 0x0E, 0x1E, 0x21, 0x07, 0x0F, 0x1F };

    rpmdata.object_type = OBJECT_ANALOG_VALUE;
    rpmdata.object_instance = 18;
    len += rpm_ack_encode_apdu_object_begin(&apdu[len], &rpmdata);
    /* the damaged property value, tag [4] */
    len += rpm_ack_encode_apdu_object_property(
        &apdu[len], 1025, BACNET_ARRAY_ALL);
    len += encode_opening_tag(&apdu[len], 4);
    memcpy(&apdu[len], crossed, sizeof(crossed));
    len += (int)sizeof(crossed);
    len += encode_closing_tag(&apdu[len], 4);
    /* a perfectly valid property after the damaged one, which must not
       be reported as a successful read either */
    BACNET_CHARACTER_STRING char_string;
    len += rpm_ack_encode_apdu_object_property(
        &apdu[len], PROP_OBJECT_NAME, BACNET_ARRAY_ALL);
    len += encode_opening_tag(&apdu[len], 4);
    characterstring_init_ansi(&char_string, "av");
    len += encode_application_character_string(&apdu[len], &char_string);
    len += encode_closing_tag(&apdu[len], 4);
    len += rpm_ack_encode_apdu_object_end(&apdu[len]);

    read_access_data = calloc(1, sizeof(BACNET_READ_ACCESS_DATA));
    zassert_not_null(read_access_data, NULL);
    test_len =
        rpm_ack_decode_service_request(apdu, len, read_access_data);
    zassert_equal(
        test_len, BACNET_STATUS_ERROR,
        "whole-list decode returned %d, expected error", test_len);
    while (read_access_data) {
        read_access_data = rpm_data_free(read_access_data);
    }
}

static unsigned Process_Success;
static unsigned Process_Error;

static void test_process_callback(
    uint32_t device_id, BACNET_READ_PROPERTY_DATA *rp_data)
{
    (void)device_id;
    if (rp_data->error_code == ERROR_CODE_SUCCESS) {
        Process_Success++;
    } else {
        Process_Error++;
    }
}

#if defined(CONFIG_ZTEST_NEW_API)
ZTEST(h_rpm_a_tests, testCrossedTagsRejectPerPropertyProcess)
#else
static void testCrossedTagsRejectPerPropertyProcess(void)
#endif
{
    uint8_t apdu[512] = { 0 };
    int len = 0;
    BACNET_RPM_DATA rpmdata = { 0 };
    BACNET_READ_PROPERTY_DATA rp_data = { 0 };
    const uint8_t crossed[] = { 0x0E, 0x1E, 0x21, 0x07, 0x0F, 0x1F };

    rpmdata.object_type = OBJECT_ANALOG_VALUE;
    rpmdata.object_instance = 18;
    len += rpm_ack_encode_apdu_object_begin(&apdu[len], &rpmdata);
    len += rpm_ack_encode_apdu_object_property(
        &apdu[len], 1025, BACNET_ARRAY_ALL);
    len += encode_opening_tag(&apdu[len], 4);
    memcpy(&apdu[len], crossed, sizeof(crossed));
    len += (int)sizeof(crossed);
    len += encode_closing_tag(&apdu[len], 4);
    len += rpm_ack_encode_apdu_object_end(&apdu[len]);

    Process_Success = 0;
    Process_Error = 0;
    rpm_ack_object_property_process(
        apdu, (unsigned)len, 1, &rp_data, test_process_callback);
    zassert_equal(Process_Success, 0, "damaged value reported as success");
    zassert_true(Process_Error >= 1, "no error callback for damaged value");
}

#if defined(CONFIG_ZTEST_NEW_API)
ZTEST(h_rpm_a_tests, testStrayAndPrematureClosingTagsRejected)
#else
static void testStrayAndPrematureClosingTagsRejected(void)
#endif
{
    uint8_t apdu[256] = { 0 };
    int len = 0;
    int test_len = 0;
    BACNET_RPM_DATA rpmdata = { 0 };
    BACNET_READ_ACCESS_DATA *read_access_data = calloc(
        1, sizeof(BACNET_READ_ACCESS_DATA));
    /* stray closing tag 5 with no matching opener, inside tag [4] */
    const uint8_t stray[] = { 0x0E, 0x21, 0x07, 0x5F, 0x0F };
    /* outer tag 0 closes while inner tag 1 is still open */
    const uint8_t premature[] = { 0x0E, 0x1E, 0x0F };

    zassert_not_null(read_access_data, NULL);

    rpmdata.object_type = OBJECT_ANALOG_VALUE;
    rpmdata.object_instance = 19;
    len += rpm_ack_encode_apdu_object_begin(&apdu[len], &rpmdata);
    len += rpm_ack_encode_apdu_object_property(
        &apdu[len], 1026, BACNET_ARRAY_ALL);
    len += encode_opening_tag(&apdu[len], 4);
    memcpy(&apdu[len], stray, sizeof(stray));
    len += (int)sizeof(stray);
    len += encode_closing_tag(&apdu[len], 4);
    len += rpm_ack_encode_apdu_object_end(&apdu[len]);
    test_len = rpm_ack_decode_service_request(apdu, len, read_access_data);
    zassert_equal(
        test_len, BACNET_STATUS_ERROR, "stray close returned %d", test_len);

    read_access_data = rpm_data_free(read_access_data);
    read_access_data = calloc(1, sizeof(BACNET_READ_ACCESS_DATA));
    memset(apdu, 0, sizeof(apdu));
    len = 0;
    rpmdata.object_instance = 20;
    len += rpm_ack_encode_apdu_object_begin(&apdu[len], &rpmdata);
    len += rpm_ack_encode_apdu_object_property(
        &apdu[len], 1027, BACNET_ARRAY_ALL);
    len += encode_opening_tag(&apdu[len], 4);
    memcpy(&apdu[len], premature, sizeof(premature));
    len += (int)sizeof(premature);
    len += encode_closing_tag(&apdu[len], 4);
    len += rpm_ack_encode_apdu_object_end(&apdu[len]);
    test_len = rpm_ack_decode_service_request(apdu, len, read_access_data);
    zassert_equal(
        test_len, BACNET_STATUS_ERROR, "premature close returned %d",
        test_len);

    while (read_access_data) {
        read_access_data = rpm_data_free(read_access_data);
    }
}

#if defined(CONFIG_ZTEST_NEW_API)
ZTEST(h_rpm_a_tests, testLegalObjectListDecodesEveryElement)
#else
static void testLegalObjectListDecodesEveryElement(void)
#endif
{
    uint8_t apdu[1024] = { 0 };
    int len = 0;
    int test_len = 0;
    unsigned count = 20;
    unsigned i = 0;
    BACNET_RPM_DATA rpmdata = { 0 };
    BACNET_READ_ACCESS_DATA *read_access_data = calloc(
        1, sizeof(BACNET_READ_ACCESS_DATA));
    BACNET_PROPERTY_REFERENCE *property = NULL;
    BACNET_APPLICATION_DATA_VALUE *value = NULL;
    unsigned values = 0;

    zassert_not_null(read_access_data, NULL);
    rpmdata.object_type = OBJECT_DEVICE;
    rpmdata.object_instance = 260001;
    len += rpm_ack_encode_apdu_object_begin(&apdu[len], &rpmdata);
    len += rpm_ack_encode_apdu_object_property(
        &apdu[len], PROP_OBJECT_LIST, BACNET_ARRAY_ALL);
    len += encode_opening_tag(&apdu[len], 4);
    for (i = 0; i < count; i++) {
        len += encode_application_object_id(
            &apdu[len], (BACNET_OBJECT_TYPE)(i % 5), i);
    }
    len += encode_closing_tag(&apdu[len], 4);
    len += rpm_ack_encode_apdu_object_end(&apdu[len]);

    test_len = rpm_ack_decode_service_request(apdu, len, read_access_data);
    zassert_equal(test_len, len, "decode consumed %d of %d octets",
        test_len, len);
    property = read_access_data->listOfProperties;
    zassert_not_null(property, NULL);
    zassert_equal(
        property->propertyIdentifier, PROP_OBJECT_LIST, NULL);
    value = property->value;
    while (value) {
        zassert_equal(
            value->tag, BACNET_APPLICATION_TAG_OBJECT_ID, NULL);
        values++;
        value = value->next;
    }
    zassert_equal(values, count, "decoded %u of %u object ids", values,
        count);

    while (read_access_data) {
        read_access_data = rpm_data_free(read_access_data);
    }
}

#if defined(CONFIG_ZTEST_NEW_API)
ZTEST_SUITE(h_rpm_a_tests, NULL, NULL, NULL, NULL, NULL);
#else
void test_main(void)
{
    ztest_test_suite(
        h_rpm_a_tests,
        ztest_unit_test(testMalformedTag4PayloadReturnsError),
        ztest_unit_test(testCrossedTagsRejectWholeAck),
        ztest_unit_test(testCrossedTagsRejectPerPropertyProcess),
        ztest_unit_test(testStrayAndPrematureClosingTagsRejected),
        ztest_unit_test(testLegalObjectListDecodesEveryElement));
    ztest_run_test_suite(h_rpm_a_tests);
}
#endif

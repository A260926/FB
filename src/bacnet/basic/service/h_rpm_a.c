/**
 * @file
 * @brief A basic ReadPropertyMultile-Ack service handler
 * @author Steve Karg <skarg@users.sourceforge.net>
 * @date 2008
 * @copyright SPDX-License-Identifier: MIT
 */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
/* BACnet Stack defines - first */
#include "bacnet/bacdef.h"
/* BACnet Stack API */
#include "bacnet/bacdcode.h"
#include "bacnet/basic/binding/address.h"
#include "bacnet/npdu.h"
#include "bacnet/apdu.h"
#include "bacnet/bactext.h"
#include "bacnet/rpm.h"
/* some demo stuff needed */
#include "bacnet/basic/object/device.h"
#include "bacnet/basic/services.h"
#include "bacnet/basic/sys/debug.h"
#include "bacnet/basic/tsm/tsm.h"
#include "bacnet/datalink/datalink.h"

#define PRINTF debug_printf_stdout

/** Decode the received RPM data and make a linked list of the results.
 * @ingroup DSRPM
 *
 * @param apdu [in] The received apdu data.
 * @param apdu_len [in] Total length of the apdu.
 * @param read_access_data [out] Pointer to the head of the linked list
 *          where the RPM data is to be stored.
 * @return The number of bytes decoded, or BACNET_STATUS_ERROR on error
 */
int rpm_ack_decode_service_request(
    const uint8_t *apdu,
    int apdu_len,
    BACNET_READ_ACCESS_DATA *read_access_data)
{
    int decoded_len = 0; /* return value */
    uint32_t error_value = 0; /* decoded error value */
    int len = 0; /* number of bytes returned from decoding */
    int data_len = 0; /* bytes of the current property value */
    int tag_len = 0; /* length of a tag */
    BACNET_READ_ACCESS_DATA *rpm_object;
    BACNET_READ_ACCESS_DATA *old_rpm_object;
    BACNET_PROPERTY_REFERENCE *rpm_property;
    BACNET_PROPERTY_REFERENCE *old_rpm_property;
    BACNET_APPLICATION_DATA_VALUE *value;
    BACNET_APPLICATION_DATA_VALUE *old_value;
    int value_remaining = 0; /* octets left inside the current tag [4] */

    if (!read_access_data) {
        return 0;
    }
    rpm_object = read_access_data;
    old_rpm_object = rpm_object;
    while (rpm_object && apdu_len) {
        len = rpm_ack_decode_object_id(
            apdu, apdu_len, &rpm_object->object_type,
            &rpm_object->object_instance);
        if (len <= 0) {
            old_rpm_object->next = NULL;
            if (rpm_object != read_access_data) {
                /* don't free original */
                free(rpm_object);
                rpm_object = NULL;
            }
            break;
        }
        decoded_len += len;
        apdu_len -= len;
        apdu += len;
        rpm_property = calloc(1, sizeof(BACNET_PROPERTY_REFERENCE));
        rpm_object->listOfProperties = rpm_property;
        old_rpm_property = rpm_property;
        while (rpm_property && apdu_len) {
            if (bacnet_is_closing_tag_number(apdu, apdu_len, 1, &tag_len)) {
                /* end of list-of-results [1] of this object: drop the
                   fresh, still empty property allocated for the next
                   loop iteration */
                old_rpm_property->next = NULL;
                if (rpm_object->listOfProperties == rpm_property) {
                    rpm_object->listOfProperties = NULL;
                }
                free(rpm_property);
                rpm_property = NULL;
                decoded_len += tag_len;
                apdu_len -= tag_len;
                apdu += tag_len;
                break;
            }
            len = rpm_ack_decode_object_property(
                apdu, apdu_len, &rpm_property->propertyIdentifier,
                &rpm_property->propertyArrayIndex);
            if (len <= 0) {
                old_rpm_property->next = NULL;
                if (rpm_object->listOfProperties == rpm_property) {
                    /* was this the only property in the list? */
                    rpm_object->listOfProperties = NULL;
                }
                free(rpm_property);
                rpm_property = NULL;
                break;
            }
            decoded_len += len;
            apdu_len -= len;
            apdu += len;
            if (apdu_len &&
                bacnet_is_opening_tag_number(apdu, apdu_len, 4, &tag_len)) {
                /* validate the whole propertyValue [4] in one linear
                   pass: crossed, stray or missing closing tags, values
                   that run past the buffer, oversized length fields and
                   excessive nesting are all rejected here */
                data_len = bacnet_enclosed_data_length(apdu, apdu_len);
                if (data_len < 0) {
                    debug_log_fprintf(
                        DEBUG_LOG_ERROR, stderr,
                        "RPM Ack: invalid enclosed property value length\n");
                    return BACNET_STATUS_ERROR;
                }
                /* propertyValue opening tag */
                decoded_len += tag_len;
                apdu_len -= tag_len;
                apdu += tag_len;
                /* octets of application data between the tag [4] pair */
                value_remaining = data_len;
                value = calloc(1, sizeof(BACNET_APPLICATION_DATA_VALUE));
                rpm_property->value = value;
                if (value_remaining == 0) {
                    /* Special case for an empty array or list */
                    if (value) {
                        bacapp_value_list_init(value, 1);
                        value->tag = BACNET_APPLICATION_TAG_EMPTYLIST;
                    }
                } else {
                    /* one or more (array or list) elements to decode.
                       The element decoders only see the octets that
                       belong to this propertyValue, and the remaining
                       counter keeps every decode inside its bounds. */
                    while (value && (value_remaining > 0)) {
                        len = bacapp_decode_known_array_property(
                            apdu, value_remaining, value,
                            rpm_object->object_type,
                            rpm_property->propertyIdentifier,
                            rpm_property->propertyArrayIndex);
                        /* If len == 0 then nothing consumed the payload,
                           which cannot make progress inside a property
                           value that still has octets left. */
                        if (len < 0) {
                            /* problem decoding */
                            len = value_remaining;
                            bacapp_value_list_init(value, 1);
                        } else if (len == 0) {
                            debug_log_fprintf(
                                DEBUG_LOG_ERROR, stderr,
                                "RPM Ack: decoded %s:%s len=%d\n",
                                bactext_object_type_name(
                                    rpm_object->object_type),
                                bactext_property_name(
                                    rpm_property->propertyIdentifier),
                                len);
                            return BACNET_STATUS_ERROR;
                        }
                        if (len > value_remaining) {
                            debug_log_fprintf(
                                DEBUG_LOG_ERROR, stderr,
                                "RPM Ack: decoded length exceeds property "
                                "value length\n");
                            return BACNET_STATUS_ERROR;
                        }
                        decoded_len += len;
                        apdu_len -= len;
                        apdu += len;
                        value_remaining -= len;
                        if (value_remaining > 0) {
                            /* another array or list element follows */
                            old_value = value;
                            value = calloc(
                                1, sizeof(BACNET_APPLICATION_DATA_VALUE));
                            old_value->next = value;
                        }
                    }
                    if (value_remaining != 0) {
                        debug_log_fprintf(
                            DEBUG_LOG_ERROR, stderr,
                            "RPM Ack: invalid remaining length while "
                            "decoding property value\n");
                        return BACNET_STATUS_ERROR;
                    }
                }
                /* the strict scan above guarantees the matching tag [4]
                   closing tag is exactly here */
                if (!bacnet_is_closing_tag_number(
                        apdu, apdu_len, 4, &tag_len)) {
                    debug_log_fprintf(
                        DEBUG_LOG_ERROR, stderr,
                        "RPM Ack: missing closing tag for property value\n");
                    return BACNET_STATUS_ERROR;
                }
                decoded_len += tag_len;
                apdu_len -= tag_len;
                apdu += tag_len;
            } else if (
                apdu_len &&
                bacnet_is_opening_tag_number(apdu, apdu_len, 5, &tag_len)) {
                /* propertyAccessError */
                decoded_len += tag_len;
                apdu_len -= tag_len;
                apdu += tag_len;
                /* decode the class and code sequence */
                len = bacnet_enumerated_application_decode(
                    apdu, apdu_len, &error_value);
                if (len <= 0) {
                    debug_log_fprintf(
                        DEBUG_LOG_ERROR, stderr,
                        "RPM Ack: unable to decode error class!\n");
                    return BACNET_STATUS_ERROR;
                }
                decoded_len += len;
                apdu_len -= len;
                apdu += len;
                rpm_property->error.error_class =
                    (BACNET_ERROR_CLASS)error_value;
                len = bacnet_enumerated_application_decode(
                    apdu, apdu_len, &error_value);
                if (len <= 0) {
                    debug_log_fprintf(
                        DEBUG_LOG_ERROR, stderr,
                        "RPM Ack: unable to decode error code!\n");
                    return BACNET_STATUS_ERROR;
                }
                decoded_len += len;
                apdu_len -= len;
                apdu += len;
                rpm_property->error.error_code = (BACNET_ERROR_CODE)error_value;
                if (!bacnet_is_closing_tag_number(
                        apdu, apdu_len, 5, &tag_len)) {
                    debug_log_fprintf(
                        DEBUG_LOG_ERROR, stderr,
                        "RPM Ack: expected closing tag for property access "
                        "error\n");
                    return BACNET_STATUS_ERROR;
                }
                decoded_len += tag_len;
                apdu_len -= tag_len;
                apdu += tag_len;
            } else {
                /* neither a propertyValue nor a propertyAccessError */
                debug_log_fprintf(
                    DEBUG_LOG_ERROR, stderr,
                    "RPM Ack: expected property value or access error tag\n");
                return BACNET_STATUS_ERROR;
            }
            old_rpm_property = rpm_property;
            rpm_property = calloc(1, sizeof(BACNET_PROPERTY_REFERENCE));
            old_rpm_property->next = rpm_property;
        }
        /* the list-of-results [1] closing tag was consumed above;
           rpm_decode_object_end() is only a tolerant length probe */
        if (apdu_len) {
            old_rpm_object = rpm_object;
            rpm_object = calloc(1, sizeof(BACNET_READ_ACCESS_DATA));
            old_rpm_object->next = rpm_object;
        }
    }

    if (apdu_len != 0) {
        /* trailing octets that do not form a complete object result */
        return BACNET_STATUS_ERROR;
    }

    return decoded_len;
}

/* for debugging... */
void rpm_ack_print_data(BACNET_READ_ACCESS_DATA *rpm_data)
{
#ifdef BACAPP_PRINT_ENABLED
    BACNET_OBJECT_PROPERTY_VALUE object_value; /* for bacapp printing */
#endif
    BACNET_PROPERTY_REFERENCE *listOfProperties = NULL;
    BACNET_APPLICATION_DATA_VALUE *value = NULL;
    bool array_value = false;

    if (rpm_data) {
        PRINTF(
            "%s #%lu\r\n", bactext_object_type_name(rpm_data->object_type),
            (unsigned long)rpm_data->object_instance);
        PRINTF("{\r\n");
        listOfProperties = rpm_data->listOfProperties;
        while (listOfProperties) {
            if ((listOfProperties->propertyIdentifier < 512) ||
                (listOfProperties->propertyIdentifier > 4194303)) {
                /* Enumerated values 0-511 and 4194304+ are reserved
                   for definition by ASHRAE.*/
                PRINTF(
                    "    %s: ",
                    bactext_property_name(
                        listOfProperties->propertyIdentifier));
            } else {
                /* Enumerated values 512-4194303 may be used
                    by others subject to the procedures and
                    constraints described in Clause 23. */
                PRINTF(
                    "    proprietary %u: ",
                    (unsigned)listOfProperties->propertyIdentifier);
            }
            if (listOfProperties->propertyArrayIndex != BACNET_ARRAY_ALL) {
                PRINTF("[%d]", listOfProperties->propertyArrayIndex);
            }
            value = listOfProperties->value;
            if (value) {
                if (value->next) {
                    PRINTF("{");
                    array_value = true;
                } else {
                    array_value = false;
                }
#ifdef BACAPP_PRINT_ENABLED
                object_value.object_type = rpm_data->object_type;
                object_value.object_instance = rpm_data->object_instance;
#endif
                while (value) {
#ifdef BACAPP_PRINT_ENABLED
                    object_value.object_property =
                        listOfProperties->propertyIdentifier;
                    object_value.array_index =
                        listOfProperties->propertyArrayIndex;
                    object_value.value = value;
                    bacapp_print_value(stdout, &object_value);
#endif
                    if (value->next) {
                        PRINTF(",\r\n        ");
                    } else {
                        if (array_value) {
                            PRINTF("}\r\n");
                        } else {
                            PRINTF("\r\n");
                        }
                    }
                    value = value->next;
                }
            } else {
                /* AccessError */
                PRINTF(
                    "BACnet Error: %s: %s\r\n",
                    bactext_error_class_name(
                        (int)listOfProperties->error.error_class),
                    bactext_error_code_name(
                        (int)listOfProperties->error.error_code));
            }
            listOfProperties = listOfProperties->next;
        }
        PRINTF("}\r\n");
    }
}

/**
 * Free the allocated memory from a ReadPropertyMultiple ACK.
 * @param rpm_data - #BACNET_READ_ACCESS_DATA
 * @return RPM data from the next element in the linked list
 */
BACNET_READ_ACCESS_DATA *rpm_data_free(BACNET_READ_ACCESS_DATA *rpm_data)
{
    BACNET_READ_ACCESS_DATA *old_rpm_data = NULL;
    BACNET_PROPERTY_REFERENCE *rpm_property = NULL;
    BACNET_PROPERTY_REFERENCE *old_rpm_property = NULL;
    BACNET_APPLICATION_DATA_VALUE *value = NULL;
    BACNET_APPLICATION_DATA_VALUE *old_value = NULL;

    if (rpm_data) {
        rpm_property = rpm_data->listOfProperties;
        while (rpm_property) {
            value = rpm_property->value;
            while (value) {
                old_value = value;
                value = value->next;
                free(old_value);
                old_value = NULL;
            }
            old_rpm_property = rpm_property;
            rpm_property = rpm_property->next;
            free(old_rpm_property);
            old_rpm_property = NULL;
        }
        old_rpm_data = rpm_data;
        rpm_data = rpm_data->next;
        free(old_rpm_data);
        old_rpm_data = NULL;
    }

    return rpm_data;
}

/** Handler for a ReadPropertyMultiple ACK.
 * @ingroup DSRPM
 * For each read property, print out the ACK'd data for debugging,
 * and free the request data items from linked property list.
 *
 * @param service_request [in] The contents of the service request.
 * @param service_len [in] The length of the service_request.
 * @param src [in] BACNET_ADDRESS of the source of the message
 * @param service_data [in] The BACNET_CONFIRMED_SERVICE_DATA information
 *                          decoded from the APDU header of this message.
 */
void handler_read_property_multiple_ack(
    uint8_t *service_request,
    uint16_t service_len,
    BACNET_ADDRESS *src,
    BACNET_CONFIRMED_SERVICE_ACK_DATA *service_data)
{
    int len = 0;
    BACNET_READ_ACCESS_DATA *rpm_data;

    (void)src;
    (void)service_data; /* we could use these... */

    rpm_data = calloc(1, sizeof(BACNET_READ_ACCESS_DATA));
    if (rpm_data) {
        len = rpm_ack_decode_service_request(
            service_request, service_len, rpm_data);
        if (len > 0) {
            while (rpm_data) {
                rpm_ack_print_data(rpm_data);
                rpm_data = rpm_data_free(rpm_data);
            }
        } else {
            debug_log_fprintf(
                DEBUG_LOG_ERROR, stderr,
                "RPM Ack Malformed! Freeing memory...\n");
            while (rpm_data) {
                rpm_data = rpm_data_free(rpm_data);
            }
        }
    }
}

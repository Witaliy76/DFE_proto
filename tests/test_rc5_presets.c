/* SPDX-License-Identifier: MIT
 * Builders of the preset additions made after rc4: refusals and buffer sizes.
 * The wire format itself is covered by vectors/presets_rc5.json. */
#include <stdio.h>
#include <string.h>
#include "dfe_proto_v1.h"

static int failures;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main(void)
{
    static const uint8_t zero[16] = { 0 }, id[16] = { 1 }, rid[16] = { 2 };
    uint8_t out[DFE_PROTO_MAX_PAYLOAD];
    dfe_preset_save_current save;
    dfe_preset_manage man, got;
    dfe_extension ext;

    CHECK(DFE_CAP_PRESET_MANAGE == 0x04000000u && DFE_CAP_PRESET_SAVE_NOW == 0x08000000u);

    memset(&save, 0, sizeof(save));
    save.preset_id = id;
    save.request_id = rid;
    CHECK(dfe_preset_save_current_build(&save, out, sizeof(out)) == 33u); /* as in rc4 */
    save.save_mode = DFE_PRESET_SAVE_NOW; /* ignored without the flag */
    CHECK(dfe_preset_save_current_build(&save, out, sizeof(out)) == 33u);
    save.has_save_mode = 1;
    CHECK(dfe_preset_save_current_build(&save, out, 36u) == 36u);
    CHECK(dfe_preset_save_current_build(&save, out, 35u) == 0u);
    save.save_mode = 2;
    CHECK(dfe_preset_save_current_build(&save, out, sizeof(out)) == 0u);

    memset(&man, 0, sizeof(man));
    man.preset_id = id;
    man.request_id = rid;
    CHECK(dfe_preset_manage_build(&man, out, sizeof(out)) == 0u); /* action 0 */
    man.action = DFE_PRESET_MANAGE_RENAME;
    CHECK(dfe_preset_manage_build(&man, out, sizeof(out)) == 0u); /* no name */
    man.name.ptr = "12345678901234567890123456789012";
    man.name.len = 32;
    CHECK(dfe_preset_manage_build(&man, out, sizeof(out)) == 0u);
    man.name.len = 31;
    CHECK(dfe_preset_manage_build(&man, out, 66u) == 66u);
    CHECK(dfe_preset_manage_build(&man, out, 65u) == 0u);
    man.has_save_mode = 1;
    man.save_mode = 2;
    CHECK(dfe_preset_manage_build(&man, out, sizeof(out)) == 0u);
    man.save_mode = DFE_PRESET_SAVE_NOW;
    CHECK(dfe_preset_manage_build(&man, out, 69u) == 69u);
    CHECK(dfe_preset_manage_build(&man, out, 68u) == 0u);
    man.action = DFE_PRESET_MANAGE_DELETE;
    CHECK(dfe_preset_manage_build(&man, out, sizeof(out)) == 0u); /* a name is not allowed */
    man.name.len = 0;
    CHECK(dfe_preset_manage_build(&man, out, 37u) == 37u);
    CHECK(dfe_preset_manage_build(&man, out, 36u) == 0u);
    CHECK(dfe_preset_manage_build(&man, out, 33u) == 0u);
    CHECK(dfe_preset_manage_parse(out, 0, &got) == 0);
    man.request_id = zero;
    CHECK(dfe_preset_manage_build(&man, out, sizeof(out)) == 0u);
    man.request_id = NULL;
    CHECK(dfe_preset_manage_build(&man, out, sizeof(out)) == 0u);

    CHECK(dfe_extension_parse(NULL, 2, &ext) == 0);
    CHECK(dfe_extension_parse(out, DFE_PROTO_MAX_PAYLOAD + 1u, &ext) == 0);

    printf("rc5 presets: %d failures\n", failures);
    return failures ? 1 : 0;
}

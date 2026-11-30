#include <stdio.h>
#include <string.h>

#include "nvm3.h"
#include "nvm3_default.h"

#include "checkpoint_manager.h"

#define CHECKPOINT_KEY     (NVM3_KEY_MIN + 1)
#define CHECKPOINT_MAGIC   0xCC71
#define CHECKPOINT_VERSION 2

typedef struct
{
    uint16_t magic;
    uint16_t version;
    checkpoint_data_t data;

} checkpoint_record_t;

static bool nvm3_ready = false;

void checkpoint_manager_init(void)
{
    sl_status_t status;

    printf("Checkpoint: initializing NVM3\r\n");
    status = nvm3_initDefault();
    if (status != SL_STATUS_OK)
    {
        if (status == 0x005E /* SL_STATUS_NVM3_NO_VALID_PAGES */)
        {
            printf("Checkpoint: NVM3 no valid pages. Erasing and reformatting...\r\n");
            nvm3_eraseAll(nvm3_defaultHandle);
            
            /* Retry initialization after format */
            status = nvm3_initDefault();
            if (status == SL_STATUS_OK)
            {
                printf("Checkpoint: NVM3 formatted successfully.\r\n");
            }
        }
        
        if (status != SL_STATUS_OK)
        {
            printf("Checkpoint: NVM3 init failed (0x%lx)\r\n", (unsigned long)status);
            nvm3_ready = false;
            return;
        }
    }

    nvm3_ready = true;
    printf("Checkpoint: NVM3 initialized\r\n");
}

bool checkpoint_manager_is_ready(void)
{
    return nvm3_ready;
}

bool checkpoint_manager_load(checkpoint_data_t *out)
{
    checkpoint_record_t record;
    sl_status_t status;

    if ((!nvm3_ready) || (out == NULL))
    {
        return false;
    }

    memset(&record, 0, sizeof(record));
    status = nvm3_readData(nvm3_defaultHandle, CHECKPOINT_KEY, &record, sizeof(record));
    if (status == SL_STATUS_NOT_FOUND)
    {
        printf("No valid checkpoint\r\n");
        return false;
    }
    if (status != SL_STATUS_OK)
    {
        printf("Checkpoint: load failed (0x%lx)\r\n", (unsigned long)status);
        printf("Legacy/incompatible checkpoint size detected.\r\n");
        sl_status_t del_stat = nvm3_deleteObject(nvm3_defaultHandle, CHECKPOINT_KEY);
        if (del_stat == SL_STATUS_OK) {
            printf("Checkpoint deleted successfully. Cold boot will be used.\r\n");
        } else {
            printf("Failed to delete legacy checkpoint (0x%lx)\r\n", (unsigned long)del_stat);
        }
        return false;
    }

    if ((record.magic != CHECKPOINT_MAGIC) || (record.version != CHECKPOINT_VERSION))
    {
        printf("No valid checkpoint (magic/version mismatch)\r\n");
        printf("Legacy/incompatible checkpoint structure detected.\r\n");
        sl_status_t del_stat = nvm3_deleteObject(nvm3_defaultHandle, CHECKPOINT_KEY);
        if (del_stat == SL_STATUS_OK) {
            printf("Checkpoint deleted successfully. Cold boot will be used.\r\n");
        } else {
            printf("Failed to delete legacy checkpoint (0x%lx)\r\n", (unsigned long)del_stat);
        }
        return false;
    }

    *out = record.data;
    printf("Checkpoint restored\r\n");
    printf("Cycle count: %lu\r\n", (unsigned long)out->cycle_count);
    return true;
}

bool checkpoint_manager_save(const checkpoint_data_t *data)
{
    checkpoint_record_t record;
    sl_status_t status;

    if ((!nvm3_ready) || (data == NULL))
    {
        return false;
    }

    printf("Checkpoint: saving\r\n");
    record.magic    = CHECKPOINT_MAGIC;
    record.version  = CHECKPOINT_VERSION;
    record.data     = *data;

    status = nvm3_writeData(nvm3_defaultHandle, CHECKPOINT_KEY, &record, sizeof(record));
    if (status == SL_STATUS_OK)
    {
        printf("Checkpoint saved\r\n");
        return true;
    }

    printf("Checkpoint: save failed 0x%04lX\r\n", (unsigned long)status);
    return false;
}

void checkpoint_manager_clear(void)
{
    if (!nvm3_ready)
    {
        return;
    }

    nvm3_deleteObject(nvm3_defaultHandle, CHECKPOINT_KEY);
}

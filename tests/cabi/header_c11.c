/* The header alone compiles as C11 and declares what an application calls. */
#include "qvntuner/qvntuner.h"

int qvn_header_c11_probe(void);

int qvn_header_c11_probe(void)
{
    qvn_options options = {0};
    qvn_channel channel = {0};
    options.struct_size = sizeof options;
    channel.struct_size = sizeof channel;
    return (int)(options.struct_size + channel.struct_size) + QVN_ABI_MAJOR + QVN_STATUS_OK;
}
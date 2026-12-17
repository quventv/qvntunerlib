/* The header alone compiles as C23 and declares what an application calls. */
#include "qvntuner/qvntuner.h"

/* Uses a few names of the header, so that the unit must declare them. */
int qvn_header_c23_probe(void);

int qvn_header_c23_probe(void)
{
    qvn_guide_event event = {0};
    qvn_signal_reading reading = {0};
    event.struct_size = sizeof event;
    reading.struct_size = sizeof reading;
    return (int)(event.struct_size + reading.struct_size) + QVN_ABI_MINOR + QVN_STREAM_OPEN;
}
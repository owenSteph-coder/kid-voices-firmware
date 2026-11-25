#include "kv_voice_state.h"
#include "kv_record_buffer.h"
#include "kv_audio_pcm.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>

static void state_tests(void)
{
    kv_voice_machine_t m;
    kv_voice_machine_init(&m);
    assert(m.state==KV_IDLE);
    kv_voice_control(&m,KV_MODE_DOWN);
    assert(kv_voice_control(&m,KV_MODE_UP)==KV_ACTION_NO_MESSAGE);
    assert(m.state==KV_IDLE);
    assert(kv_voice_control(&m,KV_SET_DOWN)==KV_ACTION_RECORD);
    assert(m.state==KV_RECORDING && !m.has_message);
    assert(kv_voice_control(&m,KV_SET_DOWN)==KV_ACTION_NONE);
    assert(kv_voice_control(&m,KV_VOLUME_UP)==KV_ACTION_NONE);
    kv_voice_control(&m,KV_MODE_DOWN);
    assert(kv_voice_control(&m,KV_MODE_LONG)==KV_ACTION_NONE);
    assert(kv_voice_control(&m,KV_SET_UP)==KV_ACTION_STOP && m.stop_requested);
    kv_voice_finished(&m,true,true);
    assert(m.state==KV_MESSAGE_READY && m.has_message);
    assert(kv_voice_control(&m,KV_MODE_UP)==KV_ACTION_NONE); /* gesture began busy */
    assert(kv_voice_control(&m,KV_VOLUME_UP)==KV_ACTION_VOLUME_UP);
    kv_voice_control(&m,KV_MODE_DOWN);
    assert(kv_voice_control(&m,KV_MODE_UP)==KV_ACTION_PLAY_MESSAGE);
    assert(m.state==KV_PLAYING && !m.stop_requested);
    assert(kv_voice_control(&m,KV_SET_DOWN)==KV_ACTION_STOP);
    kv_voice_finished(&m,true,false);
    assert(m.state==KV_MESSAGE_READY && m.set_held);
    assert(kv_voice_control(&m,KV_SET_DOWN)==KV_ACTION_NONE); /* stop consumed */
    kv_voice_control(&m,KV_SET_UP);
    assert(kv_voice_control(&m,KV_SET_DOWN)==KV_ACTION_RECORD);
    kv_voice_finished(&m,true,true); /* 5s auto completion while held */
    assert(m.state==KV_MESSAGE_READY && m.set_held);
    assert(kv_voice_control(&m,KV_SET_DOWN)==KV_ACTION_NONE);
    kv_voice_control(&m,KV_SET_UP);
    kv_voice_control(&m,KV_MODE_DOWN);
    assert(kv_voice_control(&m,KV_MODE_LONG)==KV_ACTION_PLAY_REFERENCE);
    assert(kv_voice_control(&m,KV_MODE_LONG)==KV_ACTION_NONE);
    kv_voice_finished(&m,true,false);
    assert(kv_voice_control(&m,KV_MODE_UP)==KV_ACTION_NONE);
    assert(m.state==KV_MESSAGE_READY);
    kv_voice_control(&m,KV_SET_DOWN);
    kv_voice_control(&m,KV_SET_UP); /* release before worker receives request */
    assert(m.stop_requested);
    kv_voice_finished(&m,true,false);
    assert(m.state==KV_IDLE && !m.has_message);
    kv_voice_control(&m,KV_MODE_DOWN);
    assert(kv_voice_control(&m,KV_MODE_LONG)==KV_ACTION_PLAY_REFERENCE);
    kv_voice_finished(&m,false,false);
    assert(m.state==KV_ERROR);
    for (unsigned c=KV_SET_DOWN;c<=KV_TONE_REQUEST;++c)
        assert(kv_voice_control(&m,(kv_voice_control_t)c)==KV_ACTION_NONE);
    kv_voice_finished(&m,true,true);
    assert(m.state==KV_ERROR);
    unsigned random=1;
    for (unsigned run=0;run<100;++run) {
        kv_voice_machine_init(&m);
        for (unsigned n=0;n<1000;++n) {
            random=random*1664525u+1013904223u;
            kv_voice_state_t before=m.state;
            kv_voice_action_t a=kv_voice_control(&m,(kv_voice_control_t)(random%8));
            assert(m.state>=KV_IDLE && m.state<=KV_ERROR);
            if (a==KV_ACTION_RECORD) assert((before==KV_IDLE || before==KV_MESSAGE_READY) && m.state==KV_RECORDING);
            if (a==KV_ACTION_PLAY_MESSAGE) assert(m.has_message && m.state==KV_PLAYING);
            if (before==KV_ERROR) assert(m.state==KV_ERROR);
            if ((random&15)==0) kv_voice_finished(&m,true,(random&16)!=0);
            if ((random&1023)==0) kv_voice_finished(&m,false,false);
        }
    }
}
static void buffer_tests(void)
{
    int16_t *guard=malloc(KV_RECORD_MAX_BYTES+2*sizeof(int16_t));
    assert(guard);
    guard[0]=12345; guard[KV_RECORD_MAX_SAMPLES+1]=-12345;
    kv_record_buffer_t b;
    assert(!kv_record_buffer_init(&b,NULL,80000));
    assert(!kv_record_buffer_init(&b,guard+1,80001));
    assert(kv_record_buffer_init(&b,guard+1,80000));
    int16_t wire[80*4];
    for (unsigned n=0;n<80;++n) { wire[4*n]=-32768;wire[4*n+1]=123;wire[4*n+2]=32767;wire[4*n+3]=0; }
    assert(kv_record_append(&b,wire,319,0)==0 && b.samples==0);
    assert(kv_record_append(&b,wire,320,4)==0 && b.samples==0);
    for (unsigned n=0;n<1000;++n) assert(kv_record_append(&b,wire,320,KV_RECORD_MIC_SLOT)==80);
    assert(b.samples==80000 && b.samples*2==160000 && b.samples/KV_RECORD_RATE==5);
    assert(b.slots[0].peak==32768 && b.slots[0].saturated==80000);
    assert(b.slots[0].sum_squares==UINT64_C(85899345920000));
    assert(b.slots[1].peak==123 && b.slots[2].peak==32767 && b.slots[3].nonzero==0);
    assert(kv_record_append(&b,wire,4,0)==0 && b.samples==80000);
    assert(guard[0]==12345 && guard[80001]==-12345);
    for (size_t n=0;n<80000;++n) assert(b.data[n]==-32768); /* RX0, not TX2 */
    assert(kv_record_buffer_init(&b,guard+1,3));
    assert(kv_record_append(&b,wire,8,0)==2);
    assert(kv_record_append(&b,wire,8,0)==0 && b.samples==2);
    for (int value=-32768;value<=32767;++value) {
        int16_t sample=kv_record_play_sample((int16_t)value,32768,16384);
        assert(sample>=-16384 && sample<=16384);
        int16_t packed[4]; kv_pcm_pack_right(sample,packed);
        assert(packed[0]==0 && packed[1]==0 && packed[2]==sample && packed[3]==0);
    }
    assert(kv_record_play_sample(100,200,16384)==100); /* never boost */
    assert(kv_record_play_sample(-32768,32768,16384)==-16384);
    const size_t lengths[]={1,2,79,80,319,320,321,80000};
    for (size_t j=0;j<sizeof(lengths)/sizeof(lengths[0]);++j) {
        size_t length=lengths[j];
        assert(kv_pcm_envelope(0,length,320,SIZE_MAX)==0);
        assert(kv_pcm_envelope(length-1,length,320,SIZE_MAX)==0);
        for (size_t n=0;n<length;++n) {
            float e=kv_pcm_envelope(n,length,320,SIZE_MAX);
            assert(e>=0 && e<=1);
        }
    }
    free(guard);
}
int main(void)
{
    state_tests(); buffer_tests();
    puts("PASS: voice states, stop consumption, busy gestures, 100000 transitions, 5s/160000-byte bound, RX0 extraction, saturation, RAM playback attenuation and TX packing");
    return 0;
}

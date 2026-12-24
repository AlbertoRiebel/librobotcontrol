/**
 * @file encoder.c
 */

#include <stdio.h>
#include <rc/encoder.h>
#include <rc/encoder_pru.h>
#include <rc/encoder_eqep.h>
#include <rc/model.h>


/* BeagleBone AI-64: channels 1 and 2 use the SoC eQEP counters and channels 3 and 4 use the PRUs. On all other boards, as before:
 * channels 1-3 use eQEP and channel 4 uses the PRU. */
static int __ai64_encoder_init(void)
{
	if(rc_encoder_eqep_init()){
		fprintf(stderr,"ERROR: failed to run rc_encoder_eqep_init\n");
		return -1;
	}
	if(rc_encoder_pru_channel_init(3) || rc_encoder_pru_channel_init(4)){
		fprintf(stderr,"ERROR: failed to initialize the PRU encoder channels 3 and 4\n");
		rc_encoder_eqep_cleanup();
		rc_encoder_pru_channel_cleanup(3);
		rc_encoder_pru_channel_cleanup(4);
		return -1;
	}
	return 0;
}

int rc_encoder_init(void)
{
	if(rc_model()==MODEL_BB_AI64) return __ai64_encoder_init();
	if(rc_encoder_eqep_init()){
		fprintf(stderr,"ERROR: failed to run rc_encoder_eqep_init\n");
		return -1;
	}
	if(rc_encoder_pru_init()){
		fprintf(stderr,"ERROR: failed to run rc_encoder_pru_init\n");
		return -1;
	}
	return 0;
}

int rc_encoder_cleanup(void)
{
	if(rc_model()==MODEL_BB_AI64){
		rc_encoder_eqep_cleanup();
		rc_encoder_pru_channel_cleanup(3);
		rc_encoder_pru_channel_cleanup(4);
		return 0;
	}
	rc_encoder_eqep_cleanup();
	rc_encoder_pru_cleanup();
	return 0;
}



int rc_encoder_read(int ch)
{
	// sanity check
	if(ch<1 || ch >4){
		fprintf(stderr, "ERROR in rc_encoder_read, channel must be between 1 and 4\n");
		return -1;
	}
	if(rc_model()==MODEL_BB_AI64){
		if(ch>=3) return rc_encoder_pru_channel_read(ch);
		return rc_encoder_eqep_read(ch);
	}
	if(ch==4) return rc_encoder_pru_read();
	return rc_encoder_eqep_read(ch);
}

int rc_encoder_write(int ch, int value)
{
	// sanity check
	if(ch<1 || ch >4){
		fprintf(stderr, "ERROR in rc_encoder_write, channel must be between 1 and 4\n");
		return -1;
	}
	if(rc_model()==MODEL_BB_AI64){
		if(ch>=3) return rc_encoder_pru_channel_write(ch, value);
		return rc_encoder_eqep_write(ch, value);
	}
	if(ch==4) return rc_encoder_pru_write(value);
	return rc_encoder_eqep_write(ch,value);
}


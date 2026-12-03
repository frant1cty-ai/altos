/* Stand-in for libperipheral_client: AltOS powers the modem itself, so report success and "online" (event 2). */
static int h;
int pm_client_register(void*cb,void*data,const char*dev,const char*client,int*state,void**handle){ if(state)*state=2; if(handle)*handle=&h; return 0; }
int pm_client_connect(void*x){return 0;} int pm_client_disconnect(void*x){return 0;} int pm_client_unregister(void*x){return 0;}
int pm_client_event_acknowledge(void*x,int e){return 0;} const char*pm_get_name(void){return "modem";}
int pm_register_connect(void*a,void*b,void*c,void*d,void*e,void*f){return 0;} 

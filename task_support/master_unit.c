/* Compile the unmodified production translation unit; expose only its worker entry. */
#include "../src/iec60870/cs104/cs104_connection.c"
void replay_master_worker(CS104_Connection self){handleConnection(self);}

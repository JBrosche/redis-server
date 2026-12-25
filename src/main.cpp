#include <iostream>
#include "server.h"

int main(){
    kv::Server server(6380);
    server.run();
}

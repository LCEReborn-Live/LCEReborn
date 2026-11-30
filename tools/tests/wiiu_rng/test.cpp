#include "WiiUMochaRandom.hpp"
#include "WiiUSecureRandom.hpp"
#include <mocha/mocha.h>
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>
#if LCE_TEST_TLS
#include "platform/wiiu/WiiURelayTls.hpp"
#include <chrono>
#include <future>
namespace lcenet {
extern int tlsSocketSwaps;
void StartTlsSocketTest();
bool WaitForTlsSocketReader();

struct WiiURelayTlsTest
{
    static void ReaderDoesNotBlockWriter()
    {
        WiiURelayTls tls;
        // Exercise the actual BearSSL record engine in data mode with a synthetic, local TCP peer.
        // Certificate and RNG checks are exercised by Connect in the separate tests below.
        auto& engine = tls.m_client.eng;
        std::memset(&engine, 0, sizeof(engine));
        br_ssl_engine_set_buffer(&engine, tls.m_buffer, sizeof(tls.m_buffer), 1);
        engine.application_data = 1;
        engine.record_type_out = 23;
        engine.version_out = BR_TLS12;
        StartTlsSocketTest();

        std::thread reader([&] {
            unsigned char byte;
            tls.Receive(&byte, sizeof(byte), 3000);
        });
        assert(WaitForTlsSocketReader());
        auto writer = std::async(std::launch::async, [&] {
            const unsigned char byte = 1;
            return tls.SendAll(&byte, sizeof(byte));
        });
        const bool completed = writer.wait_for(std::chrono::milliseconds(750)) == std::future_status::ready;
        const bool sent = completed && writer.get();
        tls.Shutdown();
        reader.join();
        assert(sent);
        std::cout << "PASS: BearSSL writer sent a record while the reader waited.\n";
    }
};
}
#endif

using RNG=wiiu_rng::MochaRandom;
struct Mock {
    uint32_t address=0x12340000;
    std::array<uint8_t,128> bytes{};
    bool allocated=false, opened=false, unavailable=false, allocNull=false;
    bool writeFail=false, wipeFail=false, openFail=false, closeFail=false, freeTransportFail=false;
    int generateCalls=0, generateFailAt=0, readCalls=0, readFailAt=0;
    int generateFailure=-15, allocations=0, frees=0, closes=0, writes=0;
} mock;

int initCalls = 0, deinitCalls = 0;
bool initFails = false;
MochaUtilsStatus Mocha_InitLibrary() {
    ++initCalls;
    return initFails ? MOCHA_RESULT_UNKNOWN_ERROR : MOCHA_RESULT_SUCCESS;
}
MochaUtilsStatus Mocha_DeInitLibrary() {
    ++deinitCalls;
    assert(!mock.allocated && !mock.opened);
    return MOCHA_RESULT_SUCCESS;
}

int Mocha_IOSUCallSVC(uint32_t id,uint32_t* args,uint32_t count,int32_t* out) {
    if(mock.unavailable) return MOCHA_RESULT_LIB_UNINITIALIZED;
    *out=0;
    if(id==0x28) {
        assert(count==3 && args[0]==0xcaff && args[1]==128 && args[2]==64);
        assert(!mock.allocated && !mock.opened);
        if(mock.allocNull) return 0;
        mock.allocated=true; mock.allocations++;
        *out=static_cast<int32_t>(mock.address);
    } else if(id==0x33) {
        assert(count==2 && args[0]==mock.address && args[1]==0);
        assert(std::strcmp(reinterpret_cast<const char*>(mock.bytes.data()),"/dev/crypto")==0);
        if(mock.openFail) *out=-6;
        else { mock.opened=true; *out=7; }
    } else if(id==0x38) {
        assert(count==6 && args[0]==7 && args[1]==0x15 && args[2]==0 && args[3]==0);
        assert(args[4]==mock.address+64 && args[5]==32 && mock.opened);
        for(size_t i=96;i<128;i++) assert(mock.bytes[i]==0);
        if(++mock.generateCalls==mock.generateFailAt) *out=mock.generateFailure;
        else std::memset(mock.bytes.data()+64,0xa0+(mock.generateCalls%10),args[5]);
    } else if(id==0x34) {
        assert(count==1 && args[0]==7 && mock.opened);
        mock.closes++; mock.opened=false;
        if(mock.closeFail) *out=-9;
    } else if(id==0x29) {
        assert(count==2 && args[0]==0xcaff && args[1]==mock.address && mock.allocated);
        if(!mock.wipeFail) for(auto b:mock.bytes) assert(b==0);
        mock.frees++; mock.allocated=false;
        *out=12345; // void function return must not be interpreted.
        if(mock.freeTransportFail) return MOCHA_RESULT_UNKNOWN_ERROR;
    } else assert(false);
    std::this_thread::yield();
    return 0;
}
MochaUtilsStatus Mocha_IOSUMemoryWrite(uint32_t address,const uint8_t* data,uint32_t size) {
    assert(mock.allocated && address==mock.address && size==128);
    mock.writes++;
    const bool initialization=data[0]=='/';
    if((initialization && mock.writeFail)||(!initialization && mock.wipeFail)) return MOCHA_RESULT_UNKNOWN_ERROR;
    std::memcpy(mock.bytes.data(),data,size);
    return MOCHA_RESULT_SUCCESS;
}
MochaUtilsStatus Mocha_IOSUMemoryRead(uint32_t address,uint8_t* data,uint32_t size) {
    assert(mock.allocated && mock.opened && address==mock.address+64 && size==64);
    assert((reinterpret_cast<uintptr_t>(data)&63)==0);
    for(size_t i=0;i<size;i++) assert(data[i]==0); // Initial/previous transfer erased.
    if(++mock.readCalls==mock.readFailAt) {
        std::memcpy(data,mock.bytes.data()+64,8); // Failure may partially write.
        return MOCHA_RESULT_UNKNOWN_ERROR;
    }
    std::memcpy(data,mock.bytes.data()+64,size);
    return MOCHA_RESULT_SUCCESS;
}
void Zero(const std::array<uint8_t,65>& out) { for(auto b:out) assert(b==0); }

int main(int argc, char**) {
    if (argc > 1) {
        initFails = true;
        WiiUSecureRandom::InitializeBeforeWorkers();
        std::array<uint8_t,65> bytes;
        bytes.fill(1);
        std::string error;
        assert(!WiiUSecureRandom::Fill(bytes.data(), bytes.size(), error));
        Zero(bytes);
        assert(error.find("Mocha init=-256") != std::string::npos);
        assert(initCalls == 1 && deinitCalls == 1 && mock.allocations == 0);
        WiiUSecureRandom::ShutdownAfterWorkers();
        assert(deinitCalls == 1);
        std::cout << "PASS: unavailable Mocha aborts requests without fallback.\n";
        return 0;
    }
    RNG rng;
    std::array<uint8_t,65> out;
    out.fill(1);
    assert(rng.Fill(nullptr,0).ok());
    assert(rng.Fill(nullptr,1).error.stage==RNG::Stage::InvalidArgument);
    assert(rng.Fill(out.data(),out.size()).error.stage==RNG::Stage::NotInitialized); Zero(out);
    rng.InitializeBeforeWorkers();
    for(uint32_t address : {0x12340000u,0x90000000u}) {
        mock=Mock{}; mock.address=address;
        assert(rng.Fill(out.data(),out.size()).ok());
        assert(out[0]!=0 && out[32]!=out[0] && out[64]!=out[32]);
        assert(mock.allocations==1 && mock.frees==1 && mock.closes==1 && mock.generateCalls==3);
    }
    mock=Mock{}; mock.unavailable=true;
    auto r=rng.Fill(out.data(),out.size());
    assert(!r.ok() && !r.error.iosValid && r.error.mocha==-32); Zero(out);
    mock=Mock{}; mock.allocNull=true;
    assert(!rng.Fill(out.data(),out.size()).ok()); Zero(out); assert(mock.frees==0);
    mock=Mock{}; mock.openFail=true;
    assert(!rng.Fill(out.data(),out.size()).ok()); Zero(out); assert(mock.frees==1 && mock.closes==0);
    mock=Mock{}; mock.writeFail=true;
    assert(!rng.Fill(out.data(),out.size()).ok()); Zero(out); assert(mock.frees==1);
    for(int code:{-15,1}) {
        mock=Mock{}; mock.generateFailAt=2; mock.generateFailure=code;
        r=rng.Fill(out.data(),out.size());
        assert(!r.ok() && r.error.stage==RNG::Stage::Generate && r.error.ios==code); Zero(out);
        assert(mock.frees==1 && mock.closes==1);
    }
    mock=Mock{}; mock.readFailAt=2;
    assert(!rng.Fill(out.data(),out.size()).ok()); Zero(out);
    mock=Mock{}; mock.wipeFail=true;
    r=rng.Fill(out.data(),out.size()); assert(!r.ok() && r.cleanup.stage==RNG::Stage::WipeRemote); Zero(out);
    assert(mock.frees==1 && mock.closes==1);
    mock=Mock{}; mock.closeFail=true;
    assert(!rng.Fill(out.data(),out.size()).ok()); Zero(out); assert(mock.frees==1);
    mock=Mock{}; mock.freeTransportFail=true;
    assert(!rng.Fill(out.data(),out.size()).ok()); Zero(out);
    mock=Mock{}; mock.generateFailAt=2; mock.closeFail=true;
    r=rng.Fill(out.data(),out.size());
    assert(r.error.stage==RNG::Stage::Generate && r.cleanup.stage==RNG::Stage::CloseCrypto); Zero(out);
    mock=Mock{};
    std::vector<std::thread> workers;
    for(int i=0;i<4;i++) workers.emplace_back([&]{
        uint8_t local[33];
        for(int j=0;j<10;j++) assert(rng.Fill(local,sizeof(local)).ok());
    });
    for(auto& t:workers)t.join();
    assert(mock.allocations==40 && mock.frees==40 && mock.closes==40);
    rng.ShutdownAfterWorkers();
    assert(!rng.Fill(out.data(),out.size()).ok()); Zero(out);
    mock=Mock{};
    std::string error;
    assert(!WiiUSecureRandom::Fill(out.data(),out.size(),error)); Zero(out);
    WiiUSecureRandom::InitializeBeforeWorkers();
    WiiUSecureRandom::InitializeBeforeWorkers();
    assert(initCalls == 1);
    assert(WiiUSecureRandom::Fill(out.data(),out.size(),error) && error.empty());
    mock.generateFailAt=mock.generateCalls+1;
    assert(!WiiUSecureRandom::Fill(out.data(),out.size(),error)); Zero(out);
    assert(error.find("generate") != std::string::npos);
    mock.generateFailAt=0;
#if LCE_TEST_TLS
    struct Stop : lcenet::CancelFlag {
        bool Cancelled() const override { return true; }
    } stop;
    // Both pre-login (no token) and relay (supplemental session seed) must
    // obtain fresh entropy before client_reset takes ownership of the socket.
    for (const auto& seed : {std::string(), std::string(32, 's')}) {
        mock=Mock{};
        lcenet::tlsSocketSwaps=0;
        lcenet::TcpSocket socket;
        lcenet::WiiURelayTls tls;
        mock.generateFailAt=1;
        assert(!tls.Connect(socket, "api.lcereborn.xyz", seed, 100, stop, &error));
        assert(error.find("generate") != std::string::npos && lcenet::tlsSocketSwaps==0);
        mock=Mock{};
        mock.wipeFail=true;
        assert(!tls.Connect(socket, "api.lcereborn.xyz", seed, 100, stop, &error));
        assert(error.find("wipe") != std::string::npos && lcenet::tlsSocketSwaps==0);
        mock=Mock{};
        assert(!tls.Connect(socket, "api.lcereborn.xyz", seed, 100, stop, &error));
        assert(mock.generateCalls==1 && lcenet::tlsSocketSwaps==1);
    }
    std::cout << "PASS: real BearSSL pre-login and relay abort before reset on entropy/cleanup failure.\n";
    lcenet::WiiURelayTlsTest::ReaderDoesNotBlockWriter();
#endif
    workers.clear();
    for(int i=0;i<4;i++) workers.emplace_back([]{
        uint8_t local[33]; std::string detail;
        for(int j=0;j<10;j++) {
            if (!WiiUSecureRandom::Fill(local,sizeof(local),detail))
                for (auto b : local) assert(b == 0);
        }
    });
    WiiUSecureRandom::StopRequests();
    for (auto& t : workers) t.join();
    assert(deinitCalls == 0);
    assert(!WiiUSecureRandom::Fill(out.data(),out.size(),error)); Zero(out);
    WiiUSecureRandom::ShutdownAfterWorkers();
    WiiUSecureRandom::ShutdownAfterWorkers();
    assert(deinitCalls == 1 && mock.allocations == mock.frees && !mock.opened);
    assert(!WiiUSecureRandom::Fill(out.data(),out.size(),error)); Zero(out);
    std::cout << "PASS: process ownership, concurrent stop, join-before-deinit and failure diagnostics.\n";
    std::cout<<"PASS: mock ABI arguments, aligned full-block transfer, pointer bit preservation, failure/cleanup zeroing, empty/null, serialization.\n";
}

/*
 * RadioTest.cpp
 *
 * Needs the simulated I2C bus, so only available on the pc
 */
#ifdef HOSTBUILD

#include "gtest/gtest.h"
#include "lib/I2C.h"
#include "lib/Radio.h"
#include "lib/DABReceiver.h"
#include "lib/RadioObserverIf.h"

#include <atomic>
#include <chrono>
#include <thread>

namespace
{
// The receive thread sends one update when it starts (without tuner)
class RadioObserverStub: public Hardware::RadioObserverIf
{
public:
	RadioObserverStub(): mReceiverStarts(0), mVolume(0) {};
	void radioDABUpdate(Hardware::DABInfo rdsInfo) { ++mReceiverStarts; }
	void radioStateUpdate(Hardware::RadioInfo radioInfo) { mVolume = radioInfo.mVolume; }
	std::atomic_int mReceiverStarts;
	std::atomic_int mVolume;
};

void waitForReceiver()
{
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
}
}

// Snooze followed by off switches the radio off twice
TEST(Radio, DoublePowerOffKeepsOtherUnitPlaying)
{
	RadioObserverStub observer; // Must outlive the radio
	Hardware::I2C i2c;
	Hardware::DABReceiver receiver(nullptr, nullptr, 0, 0, 0);
	Hardware::Radio radio1(i2c, 1, receiver);
	Hardware::Radio radio2(i2c, 2, receiver);
	radio1.registerRadioObserver(&observer);

	radio1.pwrOn(false, 20);
	radio2.pwrOn(false, 20);
	waitForReceiver();
	EXPECT_EQ(1, observer.mReceiverStarts);

	radio1.pwrOff();
	radio1.pwrOff();
	radio1.pwrOn(false, 20);
	waitForReceiver();
	// Radio 2 kept the receiver running, so there is no new start
	EXPECT_EQ(1, observer.mReceiverStarts);
}

// An alarm while the radio is already playing switches it on twice
TEST(Radio, DoublePowerOnStopsWithOnePowerOff)
{
	RadioObserverStub observer; // Must outlive the radio
	Hardware::I2C i2c;
	Hardware::DABReceiver receiver(nullptr, nullptr, 0, 0, 0);
	Hardware::Radio radio(i2c, 1, receiver);
	radio.registerRadioObserver(&observer);

	radio.pwrOn(false, 20);
	radio.pwrOn(false, 30);
	radio.pwrOff();
	waitForReceiver();
	EXPECT_EQ(1, observer.mReceiverStarts);

	// The receiver did stop, so now it starts again
	radio.pwrOn(false, 20);
	waitForReceiver();
	EXPECT_EQ(2, observer.mReceiverStarts);
}

// A clock unit that disappears while its radio is playing
TEST(Radio, UnregisteredObserverGetsNoReceiverUpdates)
{
	RadioObserverStub observer;
	Hardware::I2C i2c;
	Hardware::DABReceiver receiver(nullptr, nullptr, 0, 0, 0);
	Hardware::Radio radio(i2c, 1, receiver);
	radio.registerRadioObserver(&observer);
	radio.pwrOn(false, 20);
	waitForReceiver();
	EXPECT_EQ(1, observer.mReceiverStarts);

	radio.unRegisterRadioObserver(&observer);
	receiver.powerOff();
	receiver.powerOn();
	waitForReceiver();
	EXPECT_EQ(1, observer.mReceiverStarts);
}

// The step of a slow volume up takes 7,5 seconds; a new alarm may not wait for it
TEST(Radio, NewSlowVolumeUpDoesNotWaitForPrevious)
{
	Hardware::I2C i2c;
	Hardware::DABReceiver receiver(nullptr, nullptr, 0, 0, 0);
	Hardware::Radio radio(i2c, 1, receiver);

	radio.pwrOn(true, 40);
	waitForReceiver(); // Now the volume thread is sleeping
	auto start = std::chrono::steady_clock::now();
	radio.pwrOff();
	radio.pwrOn(true, 40);
	EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(3));
}

#endif

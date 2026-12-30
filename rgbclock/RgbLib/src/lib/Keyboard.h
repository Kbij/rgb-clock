/*
 * Keyboard.h
 *
 *  Created on: May 2, 2013
 *      Author: koen
 */

#ifndef KEYBOARD_H_
#define KEYBOARD_H_
#include "I2C.h"
#include "KeyboardObserverIf.h"
#include "WatchdogFeederIf.h"
#include <stdint.h>
#include <mutex>
#include <atomic>
#include <chrono>
#include <thread>
#include <set>
#include <memory>
#include <queue>

namespace Hardware
{
class MainboardControl;

class Keyboard: public Hardware::WatchdogFeederIf {
public:
	Keyboard(I2C &i2c, uint8_t address, Hardware::MainboardControl &mainboardControl);
	virtual ~Keyboard();

	void registerKeyboardObserver(KeyboardObserverIf *observer);
    void unRegisterKeyboardObserver(KeyboardObserverIf *observer);

    void keyboardState(KeyboardState state);

    bool isAttached();

    std::string feederName() const;
private:
	void init();
	void startReadThread();
	void stopReadThread();
	void readThread();
	bool readTouchStatus(uint16_t& touchStatus);
	bool readElectrodeConfig(uint8_t& electrodeConfig);

	void startKeyboardWorkerThread();
	void stopKeyboardWorkerThread();
	void keyboardWorkerThread();

	// The watchdog must follow both threads separately
	class WorkerFeeder: public Hardware::WatchdogFeederIf
	{
	public:
		std::string feederName() const { return "KeyboardWorker"; }
	};

	I2C &mI2C;
	std::atomic_bool mAttached;
	// Only used by the read thread
	bool mCanVerifyChip;
	bool mReadFailing;
	std::chrono::steady_clock::time_point mReadFailingSince;
	const uint8_t mAddress;
    Hardware::MainboardControl &mMainboardControl;
	std::atomic<KeyboardState> mKeyboardState;
	std::vector<uint16_t> mKeyHistory;
    std::unique_ptr<std::thread> mReadThread;
    std::atomic_bool mReadThreadRunning;
    std::set<KeyboardObserverIf*> mKeyboardObservers;
    std::recursive_mutex mKeyboardObserversMutex;

    std::atomic_bool mKeyboardWorkerRunning;
    std::unique_ptr<std::thread> mKeyboardWorkerThread;
    std::queue<KeyboardInfo> mKeyboardQueue;
    std::mutex	mKeyboardQueueMutex;
    WorkerFeeder mWorkerFeeder;
};

}
#endif /* KEYBOARD_H_ */

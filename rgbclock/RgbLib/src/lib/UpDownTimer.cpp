/*
 * UpDownTimer.cpp
 *
 *  Created on: Apr 16, 2015
 *      Author: koen
 */

#include "UpDownTimer.h"
#include "UpDownDeviceIf.h"
#include <glog/logging.h>
#include <cmath>

namespace Hardware {

UpDownTimer::UpDownTimer(UpDownDeviceIf& device):
		mDevice(device),
		mThread(),
		mThreadMutex(),
		mSleepMutex(),
		mSleepCondition(),
	    mThreadRunning(false),
	    mStep(0),
	    mTotalSteps(0),
	    mThreadIntervalms(0),
	    mDown(false)
{

}

UpDownTimer::~UpDownTimer()
{
	stopDimmerThread();
}

void UpDownTimer::initiateUp(int target, int timeSeconds)
{
    std::lock_guard<std::mutex> lk_guard(mThreadMutex);

	stopDimmerThread(); // It uses the values that are calculated below
	calculate(target, timeSeconds);
	mDown = false;
	startDimmerThread();
}

void UpDownTimer::initiateDown(int current, int timeSeconds)
{
    std::lock_guard<std::mutex> lk_guard(mThreadMutex);

	stopDimmerThread(); // It uses the values that are calculated below
	calculate(current, timeSeconds);
	mDown = true;
	startDimmerThread();
}

void UpDownTimer::cancelDimmer()
{
	{
		std::lock_guard<std::mutex> lk_guard(mSleepMutex);
		mThreadRunning = false;
	}
	// Wake up the thread; with a slow volume up it sleeps for seconds
	mSleepCondition.notify_all();
}

void UpDownTimer::calculate(int steps, int timeSeconds)
{
	LOG(INFO) << "Calculated, steps=" << steps<< ", seconds=" << timeSeconds;
	mTotalSteps = steps;
	if (steps > (timeSeconds * 1000))
	{
		mStep = (int) ceil(((double)steps / ((double)timeSeconds * 1000)));
		mThreadIntervalms = 1;
	}
	else
	{
		mStep = 1;
		mThreadIntervalms = (int) (((double) timeSeconds * 1000) / (double) steps);
	}
	LOG(INFO) << "Calculated, step=" << mStep << ", interval=" << mThreadIntervalms;
}

void UpDownTimer::startDimmerThread()
{
	mThreadRunning = true;
	mThread.reset(new std::thread(&UpDownTimer::dimmerThread, this));
}

void UpDownTimer::stopDimmerThread()
{
	cancelDimmer();

    if (mThread)
    {
    	mThread->join();
        mThread.reset();
    }
}

void UpDownTimer::dimmerThread()
{
	pthread_setname_np(pthread_self(), "UpDown Timer Thread");
	int totalSteps = mTotalSteps;
	int step = mStep;
	LOG(INFO) << "UpDownTimer thread started";

	while (mThreadRunning && (totalSteps > 0))
	{
	   {
		   std::unique_lock<std::mutex> lock(mSleepMutex);
		   mSleepCondition.wait_for(lock, std::chrono::milliseconds(mThreadIntervalms), [this] { return !mThreadRunning; });
	   }
	   if (mThreadRunning)
	   { // If still running
		   if (mDown)
		   {
			   // Down is forever, until stopped
			   mDevice.down(step);
		   }
		   else
		   {
			   totalSteps -= step;
			   mDevice.up(step);
		   }
	   }
	}

	LOG(INFO) << "UpDownTimer thread stopped";
}

} /* namespace Hardware */

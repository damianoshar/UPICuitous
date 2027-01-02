#include "OscScrubReceiver.h"

//==============================================================================
juce::String OscScrubReceiver::statusText() const
{
    if (! oscEnabled)
        return "OSC off";

    juce::String s;
    s << (oscListening ? "UDP " + juce::String (oscPort) + " listening"
                       : "UDP " + juce::String (oscPort) + " unavailable");
    if (oscMulticastEnabled)
        s << "  |  " << (multicastListening
                        ? "multicast " + oscMulticastGroup + ":" + juce::String (oscMulticastPort)
                        : "multicast unavailable");
    else
        s << "  |  multicast off";
    return s;
}

//==============================================================================
void OscScrubReceiver::start()
{
    stop();

    if (! oscEnabled)
        return;

    // v1.29: the phone sends /upic/scrub to UDP 9000 ...
    oscListening = oscReceiver.connect (oscPort);
    if (oscListening)
        oscReceiver.addListener (this);

    // ... and MobMuPlat's default output is multicast 224.0.0.1:54321, which
    // works even when the phone's network settings cannot be changed.
    if (oscMulticastEnabled)
    {
        auto socket = std::make_unique<juce::DatagramSocket> (false);
        socket->setEnablePortReuse (true);
        if (socket->bindToPort (oscMulticastPort)
            && socket->joinMulticast (oscMulticastGroup)
            && multicastReceiver.connectToSocket (*socket))
        {
            multicastSocket = std::move (socket);
            multicastReceiver.addListener (this);
            multicastListening = true;
        }
    }
}

//==============================================================================
void OscScrubReceiver::stop()
{
    if (multicastListening)
    {
        multicastReceiver.removeListener (this);
        multicastReceiver.disconnect();
        multicastListening = false;
    }
    if (multicastSocket != nullptr)
    {
        // Closing the socket drops the membership of the previously bound group.
        multicastSocket->shutdown();
        multicastSocket.reset();
    }
    if (oscListening)
    {
        oscReceiver.removeListener (this);
        oscReceiver.disconnect();
        oscListening = false;
    }
}

//==============================================================================
void OscScrubReceiver::oscMessageReceived (const juce::OSCMessage& message)
{
    handleMessage (message);
}

void OscScrubReceiver::oscBundleReceived (const juce::OSCBundle& bundle)
{
    for (int i = 0; i < bundle.size(); ++i)
    {
        const auto& element = bundle[i];
        if (element.isMessage())
            handleMessage (element.getMessage());
        else if (element.isBundle())
            oscBundleReceived (element.getBundle());
    }
}

void OscScrubReceiver::handleMessage (const juce::OSCMessage& message)
{
    const auto address = message.getAddressPattern().toString();
    if (address.startsWith ("/upic/transport/"))
    {
        owner.networkTransportReceived (message);
        return;
    }
    if (address != "/upic/scrub" && address != "/upic/scrub/pos")
        return;
    if (message.size() < 1)
        return;

    float value = 0.0f;
    if (message[0].isFloat32())      value = message[0].getFloat32();
    else if (message[0].isInt32())
    {
        // 0/1 for a binary position, otherwise a 7-bit fader
        const int v = message[0].getInt32();
        value = v <= 1 ? (float) v : (float) v / 127.0f;
    }
    else return;

    owner.oscScrubReceived (juce::jlimit (0.0, 1.0, (double) value));
}

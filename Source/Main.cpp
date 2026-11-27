// RK-717 — samostalni program (Windows)
#include <juce_gui_basics/juce_gui_basics.h>
#include "MainComponent.h"
#include "Face.h"

class RK717App final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "RK-717"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String&) override
    {
        // ugrađeni font i za prozore s postavkama
        juce::LookAndFeel::getDefaultLookAndFeel().setDefaultSansSerifTypeface (rk::faceFont (14.0f, false).getTypefacePtr());
        window = std::make_unique<Window>();
    }
    void shutdown() override { window = nullptr; }
    void systemRequestedQuit() override
    {
        // prije izlaska pitaj za spremanje projekta (Save / Don't Save / Cancel)
        if (window != nullptr)
            if (auto* mc = dynamic_cast<rk::MainComponent*> (window->getContentComponent()))
            {
                if (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0) return; // pitanje je već otvoreno
                mc->requestQuit ([this] { quit(); });
                return;
            }
        quit();
    }

private:
    struct Window : public juce::DocumentWindow
    {
        Window() : juce::DocumentWindow ("RK-717 Sampler", juce::Colour (0xff2b221b), juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new rk::MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (360, 480, 4000, 4000);
            // veliki stol: sampler u prvom planu, televizor desno
            const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                                ? juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea : juce::Rectangle<int> (0, 0, 1600, 1000);
            centreWithSize (juce::jmin (1600, area.getWidth() - 30), juce::jmin (980, area.getHeight() - 30));
            setVisible (true);
            getContentComponent()->grabKeyboardFocus();

            // za provjeru izgleda: RK717_SNAPSHOT=<datoteka.png> spremi snimku prozora i zatvori program
            const auto snap = juce::SystemStats::getEnvironmentVariable ("RK717_SNAPSHOT", {});
            if (snap.isNotEmpty())
                juce::Timer::callAfterDelay (2500, [this, snap]
                {
                    auto img = getContentComponent()->createComponentSnapshot (getContentComponent()->getLocalBounds(), true, 1.0f);
                    juce::File f (snap); f.deleteFile();
                    juce::FileOutputStream os (f);
                    juce::PNGImageFormat().writeImageToStream (img, os);
                    os.flush();
                    juce::JUCEApplication::getInstance()->quit();
                });
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (RK717App)

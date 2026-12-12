// Tela do plugin: três abas e seletor de idioma. Incluído por Plugin.cpp depois do processador.
#pragma once

class PresenceEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PresenceEditor (PresenceProcessor& p) : AudioProcessorEditor (p), processor (p)
    {
        const auto accent = juce::Colour (0xff5865f2); // azul do Discord

        for (int i = 0; i < 3; ++i)
        {
            tabs[i].setClickingTogglesState (true);
            tabs[i].setRadioGroupId (1);
            tabs[i].setColour (juce::TextButton::buttonOnColourId, accent);
            tabs[i].onClick = [this, i] { showPage (i); };
            addAndMakeVisible (tabs[i]);
        }

        for (int i = 0; i < lang::count; ++i)
            language.addItem (U (lang::names[i]), i + 1);

        language.setSelectedId (processor.getLanguage() + 1, juce::dontSendNotification);
        language.onChange = [this]
        {
            processor.setLanguage (language.getSelectedId() - 1);
            applyLanguage();
        };
        addAndMakeVisible (language);

        // Aba 1: ID do Discord
        portal.onClick = [] { juce::URL ("https://discord.com/developers/applications").launchInDefaultBrowser(); };
        idBox.setInputRestrictions (25, "0123456789");
        idBox.setText (processor.getClientId(), false);
        reveal.onClick = [this] { showId (! idVisible); };
        save.setColour (juce::TextButton::buttonColourId, accent);
        save.onClick = [this] { processor.setClientId (idBox.getText()); };
        idHelp.setJustificationType (juce::Justification::topLeft);

        // Aba 2: o que aparece
        hide.setToggleState (processor.privateMode, juce::dontSendNotification);
        hide.onClick = [this] { processor.privateMode = hide.getToggleState(); };

        for (int i = 0; i < itemCount; ++i)
        {
            auto* toggle = toggles.add (new juce::ToggleButton());
            toggle->setToggleState (processor.isShown (i), juce::dontSendNotification);
            toggle->onClick = [this, i, toggle] { processor.setShown (i, toggle->getToggleState()); };
            addChildComponent (toggle);
        }

        // Aba 3: status
        choose.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> (T (lang::chooseTitle),
                                                           juce::File (processor.getFlpPath()), "*.flp;*.zip");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      if (fc.getResult().existsAsFile())
                                          processor.chooseFile (fc.getResult().getFullPathName());
                                  });
        };

        for (auto* c : std::initializer_list<juce::Component*> { &idHelp, &portal, &idBox, &reveal, &save, &idState,
                                                               &hide, &heading, &connection, &activity, &total,
                                                               &file, &choose, &window, &panel })
            addChildComponent (c);

        setSize (460, 420);
        showId (false);
        applyLanguage();

        const int first = processor.getClientId().isEmpty() ? 0 : 2;
        tabs[first].setToggleState (true, juce::dontSendNotification);
        showPage (first);
        startTimerHz (2);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1e2027));
        g.setColour (juce::Colour (0xff2a2d36));
        g.fillRoundedRectangle (juce::Rectangle<float> (10.0f, 86.0f, (float) getWidth() - 20.0f,
                                                        (float) getHeight() - 96.0f), 8.0f);

        if (page == 2) // bolinha: verde quando está publicando
        {
            g.setColour (processor.isPublished() ? juce::Colour (0xff3ba55d) : juce::Colour (0xfffaa61a));
            g.fillEllipse (24.0f, 108.0f, 12.0f, 12.0f);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (10);
        auto top = area.removeFromTop (28);
        language.setBounds (top.removeFromRight (130));
        area.removeFromTop (8);

        auto bar = area.removeFromTop (32);
        const int width = bar.getWidth() / 3;
        tabs[0].setBounds (bar.removeFromLeft (width).reduced (2, 0));
        tabs[1].setBounds (bar.removeFromLeft (width).reduced (2, 0));
        tabs[2].setBounds (bar.reduced (2, 0));

        const auto content = getLocalBounds().withTrimmedTop (86).withTrimmedBottom (10).reduced (22, 12);

        auto a = content;
        idHelp.setBounds (a.removeFromTop (60));
        portal.setBounds (a.removeFromTop (30).removeFromLeft (220));
        a.removeFromTop (20);
        auto row = a.removeFromTop (32);
        reveal.setBounds (row.removeFromRight (100));
        row.removeFromRight (8);
        idBox.setBounds (row);
        a.removeFromTop (12);
        save.setBounds (a.removeFromTop (34).removeFromLeft (160));
        a.removeFromTop (12);
        idState.setBounds (a.removeFromTop (48));

        auto b = content;
        hide.setBounds (b.removeFromTop (28));
        b.removeFromTop (8);
        heading.setBounds (b.removeFromTop (24));
        auto grid = b.removeFromTop (6 * 30);
        auto left = grid.removeFromLeft (grid.getWidth() / 2);
        for (int i = 0; i < toggles.size(); ++i)
            toggles[i]->setBounds (i < 6 ? left.removeFromTop (30) : grid.removeFromTop (30));

        auto c = content;
        connection.setBounds (c.removeFromTop (44).withTrimmedLeft (22));
        c.removeFromTop (6);
        activity.setBounds (c.removeFromTop (28));
        total.setBounds (c.removeFromTop (28));
        c.removeFromTop (10);
        file.setBounds (c.removeFromTop (44));
        choose.setBounds (c.removeFromTop (32).removeFromLeft (180));
        c.removeFromTop (14);
        window.setBounds (c.removeFromTop (36));
        panel.setBounds (c.removeFromTop (24));
    }

private:
    juce::String T (int key) const { return U (lang::text (processor.getLanguage(), key)); }

    void applyLanguage()
    {
        tabs[0].setButtonText (T (lang::tabId));
        tabs[1].setButtonText (T (lang::tabShow));
        tabs[2].setButtonText (T (lang::tabStatus));
        idHelp.setText (T (lang::idHelp), juce::dontSendNotification);
        portal.setButtonText (T (lang::openPortal));
        save.setButtonText (T (lang::saveId));
        reveal.setButtonText (T (idVisible ? lang::hideId : lang::showId));
        hide.setButtonText (T (lang::privateMode));
        heading.setText (T (lang::showOnDiscord), juce::dontSendNotification);
        choose.setButtonText (T (lang::chooseFile));

        for (int i = 0; i < toggles.size(); ++i)
            toggles[i]->setButtonText (T (i)); // as primeiras chaves seguem a ordem dos itens

        timerCallback();
    }

    void showPage (int index)
    {
        page = index;

        for (auto* c : std::initializer_list<juce::Component*> { &idHelp, &portal, &idBox, &reveal, &save, &idState })
            c->setVisible (page == 0);

        hide.setVisible (page == 1);
        heading.setVisible (page == 1);
        for (auto* toggle : toggles)
            toggle->setVisible (page == 1);

        for (auto* c : std::initializer_list<juce::Component*> { &connection, &activity, &total, &file,
                                                               &choose, &window, &panel })
            c->setVisible (page == 2);

        repaint();
    }

    void showId (bool visible)
    {
        idVisible = visible;
        idBox.setPasswordCharacter (visible ? (juce::juce_wchar) 0 : (juce::juce_wchar) '*');
        idBox.setText (idBox.getText(), false);
        reveal.setButtonText (T (visible ? lang::hideId : lang::showId));
    }

    void timerCallback() override
    {
        const auto set = [] (juce::Label& label, const juce::String& value)
        {
            label.setText (value, juce::dontSendNotification);
        };

        set (idState, T (processor.getConnectionKey()));
        set (connection, T (processor.getConnectionKey()));
        set (activity, T (lang::activityNow) + ": " + processor.getActivityText());
        set (total, T (lang::projectTime) + ": "
                        + U (lang::duration (processor.getLanguage(), processor.getTotal()).c_str()));
        set (file, processor.getFileText());
        set (window, T (lang::flWindow) + ": " + processor.getWindowTitle());
        set (panel, T (lang::activePanel) + ": " + processor.getPanel());
        repaint();
    }

    PresenceProcessor& processor;
    juce::TextButton tabs[3], portal, reveal, save, choose;
    juce::ComboBox language;
    juce::Label idHelp, idState, heading, connection, activity, total, file, window, panel;
    juce::TextEditor idBox;
    juce::ToggleButton hide;
    juce::OwnedArray<juce::ToggleButton> toggles;
    std::unique_ptr<juce::FileChooser> chooser;
    int page = 0;
    bool idVisible = false;
};

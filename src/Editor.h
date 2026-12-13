// Tela do plugin: Panel Picker + Rail lateral + 3 painéis modernos com animações fluidas a 60 FPS. Incluído por Plugin.cpp depois do processador.
#pragma once

class PresenceEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PresenceEditor (PresenceProcessor& p) : AudioProcessorEditor (p), processor (p)
    {
        setSize (380, 620);

        // Inicializa estados dos switches
        for (int i = 0; i < itemCount; ++i)
            itemToggleAnim[i] = processor.isShown (i) ? 1.0f : 0.0f;
        privateToggleAnim = processor.privateMode.load() ? 1.0f : 0.0f;

        // Controles da aba Discord ID
        idBox.setInputRestrictions (25, "0123456789");
        idBox.setText (processor.getClientId(), false);
        idBox.setJustification (juce::Justification::centredLeft);
        idBox.setFont (juce::FontOptions (14.5f, juce::Font::bold));
        idBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xFF1A1E2B));
        idBox.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xFF2D3448));
        idBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xFF5D6EFF));
        idBox.setColour (juce::TextEditor::textColourId, juce::Colours::white);
        addChildComponent (idBox);

        reveal.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF232838));
        reveal.setColour (juce::TextButton::textColourOffId, juce::Colour (0xFFD4DAF0));
        reveal.onClick = [this] { showId (! idVisible); };
        addChildComponent (reveal);

        save.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF5668FF));
        save.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        save.onClick = [this]
        {
            processor.setClientId (idBox.getText());
            saveFlashAnim = 1.0f;
            repaint();
        };
        addChildComponent (save);

        portal.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF1E2332));
        portal.setColour (juce::TextButton::textColourOffId, juce::Colour (0xFF9EA8C7));
        portal.onClick = [] { juce::URL ("https://discord.com/developers/applications").launchInDefaultBrowser(); };
        addChildComponent (portal);

        // Controles da aba Status
        choose.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF232838));
        choose.setColour (juce::TextButton::textColourOffId, juce::Colour (0xFFE2E6F3));
        choose.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> (T (lang::chooseTitle),
                                                           juce::File (processor.getFlpPath()), "*.flp;*.zip");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      if (fc.getResult().existsAsFile())
                                          processor.chooseFile (fc.getResult().getFullPathName());
                                      repaint();
                                  });
        };
        addChildComponent (choose);

        for (int i = 0; i < lang::count; ++i)
            language.addItem (U (lang::names[i]), i + 1);

        language.setSelectedId (processor.getLanguage() + 1, juce::dontSendNotification);
        language.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xFF1B1F2C));
        language.setColour (juce::ComboBox::outlineColourId, juce::Colour (0xFF2E3548));
        language.setColour (juce::ComboBox::textColourId, juce::Colours::white);
        language.onChange = [this]
        {
            processor.setLanguage (language.getSelectedId() - 1);
            applyLanguage();
        };
        addChildComponent (language);

        showId (false);
        applyLanguage();
        updateChildVisibility();
        lastFrameTimeMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }

    ~PresenceEditor() override { stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();

        // Fundo principal escuro profundo
        g.setColour (juce::Colour (0xFF0C0E14));
        g.fillRoundedRectangle (bounds, 18.0f);

        g.setColour (juce::Colour (0xFF1D2130));
        g.drawRoundedRectangle (bounds.reduced (0.5f), 18.0f, 1.0f);

        // Brilho sutil no topo com respiração suave e cor adaptada à aba ativa
        const juce::Colour glowTarget = (activeTab == 0) ? juce::Colour (0xFF5668FF)
                                      : (activeTab == 1) ? juce::Colour (0xFF18BA7D)
                                      : (activeTab == 2) ? juce::Colour (0xFFDF8D1B)
                                                         : juce::Colour (0xFF5265FF);
        const float glowPulse = 0.13f + 0.03f * std::sin (pulsePhase * 0.7f);
        juce::ColourGradient topGlow (glowTarget.withAlpha (glowPulse), bounds.getCentreX(), 0.0f,
                                      juce::Colour (0x000C0E14), bounds.getCentreX(), 165.0f, true);
        g.setGradientFill (topGlow);
        g.fillRoundedRectangle (bounds.withHeight (165.0f), 18.0f);

        drawHeader (g);

        const float t = easeOutCubic (viewProgress);

        // Desenha Picker Cards fazendo cross-fade + zoom/slide suave quando sai ou volta
        if (t < 0.999f)
        {
            g.saveState();
            const float pickerAlpha = 1.0f - t;
            const float pickerScale = 1.0f - 0.035f * t;
            const float pickerOffsetY = -10.0f * t;
            g.addTransform (juce::AffineTransform::translation (-bounds.getCentreX(), -bounds.getCentreY())
                                .scaled (pickerScale, pickerScale)
                                .translated (bounds.getCentreX(), bounds.getCentreY() + pickerOffsetY));
            g.beginTransparencyLayer (pickerAlpha);
            drawPickerCards (g);
            g.endTransparencyLayer();
            g.restoreState();
        }

        // Desenha Expanded View (Rail + Painel) entrando suavemente
        if (t > 0.001f)
        {
            g.saveState();
            const float expAlpha = t;
            const float expOffsetX = 18.0f * (1.0f - t);
            g.addTransform (juce::AffineTransform::translation (expOffsetX, 0.0f));
            g.beginTransparencyLayer (expAlpha);
            drawExpandedView (g);
            g.endTransparencyLayer();
            g.restoreState();
        }
    }

    void resized() override
    {
        updateChildVisibility();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto pos = e.position;
        int newHover = -1;
        int newToggleHover = -1;
        bool newHeaderHover = false;

        if (activeTab == -1)
        {
            for (int i = 0; i < 3; ++i)
                if (cardRect (i).contains (pos))
                    newHover = i;
        }
        else
        {
            if (headerTitleRect().contains (pos))
                newHeaderHover = true;

            for (int i = 0; i < 3; ++i)
                if (railButtonRect (i).contains (pos))
                    newHover = i;

            if (activeTab == 1)
            {
                for (int i = 0; i < itemCount; ++i)
                    if (toggleRowRect (i).contains (pos))
                        newToggleHover = i;
            }
            else if (activeTab == 2)
            {
                if (privateRowRect().contains (pos))
                    newToggleHover = 100;
            }
        }

        const bool anyPointer = (newHover >= 0) || (newToggleHover >= 0) || newHeaderHover;
        if (newHover != hoveredIndex || newToggleHover != hoveredToggle || newHeaderHover != headerHovered)
        {
            hoveredIndex = newHover;
            hoveredToggle = newToggleHover;
            headerHovered = newHeaderHover;
            setMouseCursor (anyPointer ? juce::MouseCursor::PointingHandCursor
                                       : juce::MouseCursor::NormalCursor);
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hoveredIndex = -1;
        hoveredToggle = -1;
        headerHovered = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto pos = e.position;

        // Clicar no cabeçalho volta para a tela dos 3 cards
        if (activeTab != -1 && headerTitleRect().contains (pos))
        {
            switchToTab (-1);
            return;
        }

        if (activeTab == -1)
        {
            for (int i = 0; i < 3; ++i)
            {
                if (cardRect (i).contains (pos))
                {
                    switchToTab (i);
                    return;
                }
            }
        }
        else
        {
            // Cliques no rail lateral esquerdo
            for (int i = 0; i < 3; ++i)
            {
                if (railButtonRect (i).contains (pos))
                {
                    switchToTab (activeTab == i ? -1 : i);
                    return;
                }
            }

            // Cliques nos 12 toggles da aba Display
            if (activeTab == 1)
            {
                for (int i = 0; i < itemCount; ++i)
                {
                    if (toggleRowRect (i).contains (pos))
                    {
                        processor.setShown (i, ! processor.isShown (i));
                        return;
                    }
                }
            }
            // Clique no switch Modo Privado na aba Status
            else if (activeTab == 2)
            {
                if (privateRowRect().contains (pos))
                {
                    processor.privateMode = ! processor.privateMode.load();
                    return;
                }
            }
        }
    }

private:
    PresenceProcessor& processor;
    int activeTab = -1; // -1 = Panel Picker (3 cards), 0 = Discord ID, 1 = Display, 2 = Status
    int renderedTab = 0; // Última aba expandida visível durante animação de saída
    int hoveredIndex = -1;
    int hoveredToggle = -1;
    bool headerHovered = false;
    bool idVisible = false;

    // Estados de animação interpolados a 60 FPS
    double lastFrameTimeMs = 0.0;
    float pulsePhase = 0.0f;
    float viewProgress = 0.0f;     // 0.0 = Picker Cards, 1.0 = Expanded View
    float tabTransition = 1.0f;    // 0.0 -> 1.0 ao trocar entre abas no rail
    float railIndicatorY = 84.0f;  // Posição Y deslizante da pílula ativa no rail
    float cardHoverAnim[3] = { 0.0f, 0.0f, 0.0f };
    float railHoverAnim[3] = { 0.0f, 0.0f, 0.0f };
    float itemToggleAnim[itemCount] = {};
    float itemHoverAnim[itemCount] = {};
    float privateToggleAnim = 0.0f;
    float privateHoverAnim = 0.0f;
    float headerHoverAnim = 0.0f;
    float saveFlashAnim = 0.0f;

    juce::TextEditor idBox;
    juce::TextButton reveal, save, portal, choose;
    juce::ComboBox language;
    std::unique_ptr<juce::FileChooser> chooser;

    static float easeOutCubic (float x)
    {
        x = juce::jlimit (0.0f, 1.0f, x);
        const float inv = 1.0f - x;
        return 1.0f - inv * inv * inv;
    }

    static float smoothApproach (float current, float target, float speed, float dt)
    {
        const float alpha = 1.0f - std::exp (-speed * dt);
        const float next = current + (target - current) * alpha;
        return std::abs (target - next) < 0.0008f ? target : next;
    }

    void switchToTab (int newTab)
    {
        if (newTab != -1)
        {
            if (activeTab != -1 && activeTab != newTab)
                tabTransition = 0.0f;
            renderedTab = newTab;
            if (activeTab == -1)
                railIndicatorY = railButtonRect (newTab).getY();
        }
        activeTab = newTab;
        updateChildVisibility();
    }

    juce::String T (int key) const { return U (lang::text (processor.getLanguage(), key)); }

    int shownCount() const
    {
        int total = 0;
        for (int i = 0; i < itemCount; ++i)
            if (processor.isShown (i))
                ++total;
        return total;
    }

    void applyLanguage()
    {
        save.setButtonText (T (lang::saveId));
        portal.setButtonText (T (lang::openPortal));
        reveal.setButtonText (T (idVisible ? lang::hideId : lang::showId));
        choose.setButtonText (T (lang::chooseFile));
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
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const float dt = juce::jlimit (0.001f, 0.05f, (float) ((nowMs - lastFrameTimeMs) * 0.001));
        lastFrameTimeMs = nowMs;

        pulsePhase += dt * 3.2f;
        if (pulsePhase > juce::MathConstants<float>::twoPi * 10.0f)
            pulsePhase -= juce::MathConstants<float>::twoPi * 10.0f;

        if (! idBox.hasKeyboardFocus (true))
        {
            const auto current = processor.getClientId();
            if (idBox.getText() != current && current.isNotEmpty() && idBox.getText().isEmpty())
                idBox.setText (current, false);
        }

        // Interpola transição entre Picker e Painel Expandido
        const float targetView = (activeTab == -1) ? 0.0f : 1.0f;
        viewProgress = smoothApproach (viewProgress, targetView, 16.0f, dt);

        // Interpola transição interna ao trocar entre abas no rail
        tabTransition = smoothApproach (tabTransition, 1.0f, 15.0f, dt);

        // Interpola indicador deslizante do rail lateral
        const float targetRailY = railButtonRect (renderedTab).getY();
        railIndicatorY = smoothApproach (railIndicatorY, targetRailY, 18.0f, dt);

        // Hover dos cards e botões do rail
        for (int i = 0; i < 3; ++i)
        {
            const float targetCardH = (activeTab == -1 && hoveredIndex == i) ? 1.0f : 0.0f;
            cardHoverAnim[i] = smoothApproach (cardHoverAnim[i], targetCardH, 16.0f, dt);

            const float targetRailH = (activeTab != -1 && hoveredIndex == i) ? 1.0f : 0.0f;
            railHoverAnim[i] = smoothApproach (railHoverAnim[i], targetRailH, 16.0f, dt);
        }

        // Interpola os 12 switches da aba Display
        for (int i = 0; i < itemCount; ++i)
        {
            const float targetOn = processor.isShown (i) ? 1.0f : 0.0f;
            itemToggleAnim[i] = smoothApproach (itemToggleAnim[i], targetOn, 20.0f, dt);

            const float targetHov = (activeTab == 1 && hoveredToggle == i) ? 1.0f : 0.0f;
            itemHoverAnim[i] = smoothApproach (itemHoverAnim[i], targetHov, 18.0f, dt);
        }

        // Interpola switch Modo Privado e hover do cabeçalho
        privateToggleAnim = smoothApproach (privateToggleAnim, processor.privateMode.load() ? 1.0f : 0.0f, 20.0f, dt);
        privateHoverAnim  = smoothApproach (privateHoverAnim, (activeTab == 2 && hoveredToggle == 100) ? 1.0f : 0.0f, 18.0f, dt);
        headerHoverAnim   = smoothApproach (headerHoverAnim, headerHovered ? 1.0f : 0.0f, 16.0f, dt);
        saveFlashAnim     = smoothApproach (saveFlashAnim, 0.0f, 5.5f, dt);

        // Sincroniza opacidade dos componentes nativos JUCE com a animação da aba
        const float childAlpha = easeOutCubic (viewProgress) * easeOutCubic (tabTransition);
        juce::Component* const childComps[] = { &idBox, &reveal, &save, &portal, &choose, &language };
        for (auto* comp : childComps)
            if (comp->isVisible())
                comp->setAlpha (childAlpha);

        repaint();
    }

    // Áreas de layout
    juce::Rectangle<float> headerTitleRect() const { return { 22.0f, 22.0f, 210.0f, 44.0f }; }

    juce::Rectangle<float> cardRect (int index) const
    {
        const float top = 84.0f + index * 172.0f;
        return { 22.0f, top, getWidth() - 44.0f, 158.0f };
    }

    juce::Rectangle<float> railButtonRect (int index) const
    {
        return { 22.0f, 84.0f + index * 54.0f, 44.0f, 44.0f };
    }

    juce::Rectangle<float> contentPanelRect() const
    {
        return { 78.0f, 84.0f, getWidth() - 100.0f, getHeight() - 106.0f };
    }

    juce::Rectangle<float> toggleRowRect (int index) const
    {
        const auto panel = contentPanelRect();
        const int col = index / 6;
        const int row = index % 6;
        const float colW = (panel.getWidth() - 28.0f) * 0.5f;
        const float x = panel.getX() + 14.0f + col * (colW + 6.0f);
        const float y = panel.getY() + 114.0f + row * 34.0f;
        return { x, y, colW, 28.0f };
    }

    juce::Rectangle<float> privateRowRect() const
    {
        const auto panel = contentPanelRect();
        return { panel.getX() + 16.0f, panel.getY() + 216.0f, panel.getWidth() - 32.0f, 36.0f };
    }

    void updateChildVisibility()
    {
        const auto panel = contentPanelRect().toNearestInt();

        idBox.setVisible (activeTab == 0);
        reveal.setVisible (activeTab == 0);
        save.setVisible (activeTab == 0);
        portal.setVisible (activeTab == 0);

        choose.setVisible (activeTab == 2);
        language.setVisible (activeTab == 2);

        if (activeTab == 0)
        {
            const int x = panel.getX() + 16;
            const int w = panel.getWidth() - 32;
            const int revW = 68;
            idBox.setBounds (x, panel.getY() + 150, w - revW - 6, 36);
            reveal.setBounds (x + w - revW, panel.getY() + 150, revW, 36);
            save.setBounds (x, panel.getY() + 196, w, 36);
            portal.setBounds (x, panel.getY() + 308, w, 34);
        }
        else if (activeTab == 2)
        {
            const int x = panel.getX() + 16;
            const int w = panel.getWidth() - 32;
            choose.setBounds (x, panel.getY() + 266, w, 34);
            language.setBounds (panel.getRight() - 146, panel.getY() + 318, 130, 30);
        }
    }

    void drawHeader (juce::Graphics& g)
    {
        const float shiftX = headerHoverAnim * 4.0f;

        if (headerHoverAnim > 0.01f && viewProgress > 0.2f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f * headerHoverAnim * viewProgress));
            g.fillRoundedRectangle (headerTitleRect().expanded (6.0f, 2.0f), 10.0f);
        }

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (17.5f, juce::Font::bold));
        g.drawText ("FL Discord Presence", (int) (22 + shiftX), 22, 200, 22, juce::Justification::centredLeft);

        g.setColour (juce::Colour (0xFF7D859B).interpolatedWith (juce::Colours::white, headerHoverAnim * 0.35f));
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (T (lang::choosePanel), (int) (22 + shiftX), 44, 200, 18, juce::Justification::centredLeft);

        // Pílula direita: "● Plugin active" com LED pulsante suave
        const bool isActive = processor.getConnectionKey() != lang::otherCopy;
        const auto pillText = T (isActive ? lang::pluginActive : lang::pluginStandby);
        const float pillW = 108.0f;
        const juce::Rectangle<float> pill (getWidth() - 22.0f - pillW, 25.0f, pillW, 26.0f);

        g.setColour (juce::Colour (0xFF171B26));
        g.fillRoundedRectangle (pill, 13.0f);
        g.setColour (juce::Colour (0xFF262C3D));
        g.drawRoundedRectangle (pill, 13.0f, 1.0f);

        const juce::Colour dotCol = isActive ? juce::Colour (0xFF2CE58B) : juce::Colour (0xFFF5A623);
        const float pulse = 0.5f + 0.5f * std::sin (pulsePhase);
        const float haloRadius = 3.0f + 3.2f * pulse;

        g.setColour (dotCol.withAlpha (0.28f * (1.0f - pulse * 0.5f)));
        g.fillEllipse (pill.getX() + 14.0f - haloRadius, pill.getCentreY() - haloRadius,
                       haloRadius * 2.0f, haloRadius * 2.0f);

        g.setColour (dotCol);
        g.fillEllipse (pill.getX() + 11.0f, pill.getCentreY() - 3.0f, 6.0f, 6.0f);

        g.setColour (juce::Colour (0xFFB8C0D4));
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (pillText, pill.withTrimmedLeft (21.0f), juce::Justification::centredLeft);
    }

    void drawPickerCards (juce::Graphics& g)
    {
        struct CardSpec
        {
            juce::String title;
            juce::Colour c1, c2;
            juce::String badge;
        };

        const bool isConnected = processor.isPublished();
        const auto idBadge = isConnected ? T (lang::connected) : T (lang::notConnected);
        const auto dispBadge = juce::String (shownCount()) + " " + T (lang::of12Shown);
        const auto statusBadge = processor.getActivityText();

        const CardSpec cards[3] =
        {
            { T (lang::tabId),     juce::Colour (0xFF5668FF), juce::Colour (0xFF232752), idBadge },
            { T (lang::tabShow),   juce::Colour (0xFF18BA7D), juce::Colour (0xFF0E3E31), dispBadge },
            { T (lang::tabStatus), juce::Colour (0xFFDF8D1B), juce::Colour (0xFF472C0A), statusBadge }
        };

        for (int i = 0; i < 3; ++i)
        {
            const float hov = easeOutCubic (cardHoverAnim[i]);
            auto r = cardRect (i).expanded (2.5f * hov, 2.0f * hov).translated (0.0f, -2.0f * hov);

            // Sombra suave sob o card ao passar o mouse
            if (hov > 0.01f)
            {
                g.setColour (cards[i].c1.withAlpha (0.20f * hov));
                g.fillRoundedRectangle (r.expanded (2.0f).translated (0.0f, 3.0f), 18.0f);
            }

            juce::ColourGradient grad (cards[i].c1.brighter (0.08f * hov), r.getX(), r.getY(),
                                       cards[i].c2.brighter (0.05f * hov), r.getRight(), r.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r, 16.0f);

            g.setColour (juce::Colours::white.withAlpha (0.12f + 0.22f * hov));
            g.drawRoundedRectangle (r, 16.0f, 1.0f + 0.4f * hov);

            // Caixa do ícone (canto superior esquerdo)
            const juce::Rectangle<float> iconBox (r.getX() + 16.0f, r.getY() + 16.0f, 36.0f, 36.0f);
            g.setColour (juce::Colours::black.withAlpha (0.24f));
            g.fillRoundedRectangle (iconBox, 10.0f);
            drawCardIcon (g, i, iconBox.getCentre(), juce::Colours::white);

            // Badge superior direito
            const float badgeW = juce::jlimit (84.0f, 185.0f, cards[i].badge.length() * 6.8f + 22.0f);
            const juce::Rectangle<float> badge (r.getRight() - 16.0f - badgeW, r.getY() + 18.0f, badgeW, 24.0f);
            g.setColour (juce::Colours::black.withAlpha (0.34f));
            g.fillRoundedRectangle (badge, 12.0f);

            g.setColour (juce::Colours::white.withAlpha (0.92f));
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText (cards[i].badge, badge.reduced (8.0f, 0.0f), juce::Justification::centred, true);

            // Título grande no canto inferior esquerdo com leve deslocamento no hover
            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
            g.drawText (cards[i].title, (int) (r.getX() + 18.0f + 4.0f * hov), (int) (r.getBottom() - 36.0f),
                        220, 24, juce::Justification::centredLeft);
        }
    }

    void drawExpandedView (juce::Graphics& g)
    {
        const juce::Colour accent[3] =
        {
            juce::Colour (0xFF5668FF),
            juce::Colour (0xFF18BA7D),
            juce::Colour (0xFFDF8D1B)
        };

        // 1. Rail lateral esquerdo (3 botões + indicador deslizante fluido)
        for (int i = 0; i < 3; ++i)
        {
            const auto r = railButtonRect (i);
            const float hov = easeOutCubic (railHoverAnim[i]);

            g.setColour (juce::Colour (0xFF171A24).brighter (0.12f * hov));
            g.fillRoundedRectangle (r, 12.0f);

            g.setColour (juce::Colour (0xFF232838).interpolatedWith (juce::Colour (0xFF424B66), hov));
            g.drawRoundedRectangle (r, 12.0f, 1.0f);
        }

        // Indicador ativo deslizante do rail
        const juce::Rectangle<float> activePill (22.0f, railIndicatorY, 44.0f, 44.0f);
        g.setColour (accent[renderedTab].withAlpha (0.25f));
        g.fillRoundedRectangle (activePill.expanded (2.0f), 14.0f);
        g.setColour (accent[renderedTab].withAlpha (0.88f));
        g.fillRoundedRectangle (activePill, 12.0f);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.drawRoundedRectangle (activePill, 12.0f, 1.4f);

        for (int i = 0; i < 3; ++i)
        {
            const auto r = railButtonRect (i);
            const float dist = juce::jlimit (0.0f, 1.0f, 1.0f - std::abs (railIndicatorY - r.getY()) / 54.0f);
            const auto iconCol = juce::Colour (0xFF7B8399).interpolatedWith (juce::Colours::white, dist);
            drawCardIcon (g, i, r.getCentre(), iconCol);
        }

        // 2. Container principal à direita
        const auto panel = contentPanelRect();
        g.setColour (juce::Colour (0xFF131620));
        g.fillRoundedRectangle (panel, 18.0f);
        g.setColour (juce::Colour (0xFF222738));
        g.drawRoundedRectangle (panel, 18.0f, 1.0f);

        // Conteúdo da aba com entrada suave (fade + leve slide vertical)
        const float tabEase = easeOutCubic (tabTransition);
        g.saveState();
        g.addTransform (juce::AffineTransform::translation (0.0f, 10.0f * (1.0f - tabEase)));
        g.beginTransparencyLayer (tabEase);

        if (renderedTab == 0)
            drawDiscordTab (g, panel);
        else if (renderedTab == 1)
            drawDisplayTab (g, panel);
        else if (renderedTab == 2)
            drawStatusTab (g, panel);

        g.endTransparencyLayer();
        g.restoreState();
    }

    void drawDiscordTab (juce::Graphics& g, juce::Rectangle<float> panel)
    {
        g.setColour (juce::Colour (0xFF6B7CFF));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText ("DISCORD ID", panel.getX() + 18.0f, panel.getY() + 18.0f, 140.0f, 16.0f,
                    juce::Justification::centredLeft);

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
        g.drawFittedText (T (lang::discordIdTitle),
                          juce::Rectangle<int> ((int) panel.getX() + 18, (int) panel.getY() + 38,
                                                (int) panel.getWidth() - 36, 48),
                          juce::Justification::topLeft, 2);

        g.setColour (juce::Colour (0xFF8C95AD));
        g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText (T (lang::idHelp),
                          juce::Rectangle<int> ((int) panel.getX() + 18, (int) panel.getY() + 88,
                                                (int) panel.getWidth() - 36, 54),
                          juce::Justification::topLeft, 3);

        // Flash sutil de confirmação ao salvar o ID
        if (saveFlashAnim > 0.01f)
        {
            const juce::Rectangle<float> btnRect (panel.getX() + 16.0f, panel.getY() + 196.0f,
                                                  panel.getWidth() - 32.0f, 36.0f);
            g.setColour (juce::Colour (0xFF2CE58B).withAlpha (0.35f * saveFlashAnim));
            g.fillRoundedRectangle (btnRect.expanded (3.0f * saveFlashAnim), 8.0f);
        }

        // Status da conexão abaixo do botão Save
        const auto connText = T (processor.getConnectionKey());
        const bool ok = processor.isPublished();
        const juce::Rectangle<float> statusBox (panel.getX() + 16.0f, panel.getY() + 248.0f,
                                                panel.getWidth() - 32.0f, 42.0f);
        g.setColour (ok ? juce::Colour (0x1F18BA7D) : juce::Colour (0xFF191D2A));
        g.fillRoundedRectangle (statusBox, 10.0f);
        g.setColour (ok ? juce::Colour (0xFF2CE58B) : juce::Colour (0xFFB0B8CC));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawFittedText (connText, statusBox.reduced (12.0f, 4.0f).toNearestInt(),
                          juce::Justification::centredLeft, 2);
    }

    void drawDisplayTab (juce::Graphics& g, juce::Rectangle<float> panel)
    {
        g.setColour (juce::Colour (0xFF1FD18B));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText ("DISPLAY", panel.getX() + 18.0f, panel.getY() + 18.0f, 100.0f, 16.0f,
                    juce::Justification::centredLeft);

        const auto pillStr = juce::String (shownCount()) + " " + T (lang::of12On);
        const juce::Rectangle<float> pill (panel.getRight() - 96.0f, panel.getY() + 16.0f, 80.0f, 22.0f);
        g.setColour (juce::Colour (0xFF103329));
        g.fillRoundedRectangle (pill, 11.0f);
        g.setColour (juce::Colour (0xFF2CE58B));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (pillStr, pill, juce::Justification::centred);

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
        g.drawFittedText (T (lang::showOnDiscord),
                          juce::Rectangle<int> ((int) panel.getX() + 18, (int) panel.getY() + 40,
                                                (int) panel.getWidth() - 36, 52),
                          juce::Justification::topLeft, 2);

        // Grade 2x6 dos 12 switches com deslizamento contínuo do knob e transição de cor
        for (int i = 0; i < itemCount; ++i)
        {
            const auto row = toggleRowRect (i);
            const float anim = easeOutCubic (itemToggleAnim[i]);
            const float hov  = easeOutCubic (itemHoverAnim[i]);

            if (hov > 0.01f)
            {
                g.setColour (juce::Colours::white.withAlpha (0.045f * hov));
                g.fillRoundedRectangle (row.expanded (3.0f, 1.0f), 7.0f);
            }

            const juce::Rectangle<float> sw (row.getX(), row.getCentreY() - 8.5f, 30.0f, 17.0f);
            const auto trackCol = juce::Colour (0xFF2A3042).interpolatedWith (juce::Colour (0xFF18BA7D), anim);
            g.setColour (trackCol);
            g.fillRoundedRectangle (sw, 8.5f);

            const float knobX = sw.getX() + 2.0f + anim * (sw.getWidth() - 17.0f);
            g.setColour (juce::Colours::white);
            g.fillEllipse (knobX, sw.getY() + 2.0f, 13.0f, 13.0f);

            const auto textCol = juce::Colour (0xFF8B93A8).interpolatedWith (juce::Colour (0xFFE9EDF7),
                                                                             juce::jmax (anim, hov * 0.6f));
            g.setColour (textCol);
            g.setFont (juce::FontOptions (11.5f, anim > 0.5f ? juce::Font::bold : juce::Font::plain));
            g.drawText (T (i), row.withTrimmedLeft (36.0f), juce::Justification::centredLeft, true);
        }

        g.setColour (juce::Colour (0xFF666F87));
        g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText (T (lang::liveChanges),
                          juce::Rectangle<int> ((int) panel.getX() + 18, (int) panel.getY() + 332,
                                                (int) panel.getWidth() - 36, 36),
                          juce::Justification::topLeft, 2);
    }

    void drawStatusTab (juce::Graphics& g, juce::Rectangle<float> panel)
    {
        g.setColour (juce::Colour (0xFFF09D28));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText ("STATUS", panel.getX() + 18.0f, panel.getY() + 18.0f, 100.0f, 16.0f,
                    juce::Justification::centredLeft);

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
        g.drawFittedText (T (lang::statusSub),
                          juce::Rectangle<int> ((int) panel.getX() + 18, (int) panel.getY() + 38,
                                                (int) panel.getWidth() - 36, 48),
                          juce::Justification::topLeft, 2);

        // Card ao vivo da atividade atual (Gravando, Usando Plugin X, Piano Roll, etc.)
        const juce::Rectangle<float> liveBox (panel.getX() + 16.0f, panel.getY() + 96.0f,
                                              panel.getWidth() - 32.0f, 106.0f);
        g.setColour (juce::Colour (0xFF1A1E2B));
        g.fillRoundedRectangle (liveBox, 12.0f);
        g.setColour (juce::Colour (0xFF2B3246));
        g.drawRoundedRectangle (liveBox, 12.0f, 1.0f);

        g.setColour (juce::Colour (0xFFF09D28));
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (T (lang::activityNow).toUpperCase(),
                    liveBox.getX() + 12.0f, liveBox.getY() + 10.0f, liveBox.getWidth() - 24.0f, 14.0f,
                    juce::Justification::centredLeft);

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (14.5f, juce::Font::bold));
        g.drawText (processor.getActivityText(),
                    liveBox.getX() + 12.0f, liveBox.getY() + 28.0f, liveBox.getWidth() - 24.0f, 22.0f,
                    juce::Justification::centredLeft, true);

        g.setColour (juce::Colour (0xFF9EA8C7));
        g.setFont (juce::FontOptions (11.5f));
        const auto timeStr = T (lang::projectTime) + ": "
                           + U (lang::duration (processor.getLanguage(), processor.getTotal()).c_str());
        g.drawText (timeStr,
                    liveBox.getX() + 12.0f, liveBox.getY() + 54.0f, liveBox.getWidth() - 24.0f, 18.0f,
                    juce::Justification::centredLeft, true);

        g.setColour (juce::Colour (0xFF7B8399));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (processor.getFileText(),
                    liveBox.getX() + 12.0f, liveBox.getY() + 74.0f, liveBox.getWidth() - 24.0f, 18.0f,
                    juce::Justification::centredLeft, true);

        // Toggle Modo Privado com deslizamento fluido
        const auto priv = privateRowRect();
        const float pAnim = easeOutCubic (privateToggleAnim);
        const float pHov  = easeOutCubic (privateHoverAnim);

        if (pHov > 0.01f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.045f * pHov));
            g.fillRoundedRectangle (priv.expanded (4.0f, 1.0f), 8.0f);
        }

        const juce::Rectangle<float> sw (priv.getX(), priv.getCentreY() - 8.5f, 30.0f, 17.0f);
        g.setColour (juce::Colour (0xFF2A3042).interpolatedWith (juce::Colour (0xFFDF8D1B), pAnim));
        g.fillRoundedRectangle (sw, 8.5f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (sw.getX() + 2.0f + pAnim * (sw.getWidth() - 17.0f), sw.getY() + 2.0f, 13.0f, 13.0f);

        g.setColour (juce::Colour (0xFFE2E6F3));
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (T (lang::privateMode), priv.withTrimmedLeft (38.0f),
                    juce::Justification::centredLeft, true);

        // Label do seletor de idioma
        g.setColour (juce::Colour (0xFF8C95AD));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (T (lang::languageLabel), panel.getX() + 18.0f, panel.getY() + 318.0f, 95.0f, 30.0f,
                    juce::Justification::centredLeft);
    }

    void drawCardIcon (juce::Graphics& g, int index, juce::Point<float> c, juce::Colour colour)
    {
        g.setColour (colour);
        juce::Path p;

        if (index == 0) // Headset / Discord
        {
            p.addRoundedRectangle (c.x - 8.0f, c.y - 5.0f, 16.0f, 11.0f, 4.0f);
            g.strokePath (p, juce::PathStrokeType (1.6f));
            g.fillEllipse (c.x - 4.5f, c.y - 1.5f, 2.5f, 2.5f);
            g.fillEllipse (c.x + 2.0f, c.y - 1.5f, 2.5f, 2.5f);
        }
        else if (index == 1) // Olho (Display)
        {
            p.startNewSubPath (c.x - 9.0f, c.y);
            p.quadraticTo (c.x, c.y - 7.0f, c.x + 9.0f, c.y);
            p.quadraticTo (c.x, c.y + 7.0f, c.x - 9.0f, c.y);
            g.strokePath (p, juce::PathStrokeType (1.6f));
            g.fillEllipse (c.x - 2.5f, c.y - 2.5f, 5.0f, 5.0f);
        }
        else // Pulso / Onda (Status)
        {
            p.startNewSubPath (c.x - 9.0f, c.y);
            p.lineTo (c.x - 4.0f, c.y);
            p.lineTo (c.x - 1.5f, c.y - 6.0f);
            p.lineTo (c.x + 1.5f, c.y + 6.0f);
            p.lineTo (c.x + 4.0f, c.y);
            p.lineTo (c.x + 9.0f, c.y);
            g.strokePath (p, juce::PathStrokeType (1.7f));
        }
    }
};

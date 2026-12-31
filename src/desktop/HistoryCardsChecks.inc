        {
            // Many series, with titles of one or two lines. Only the cards near the viewport are loaded.
            QTemporaryDir shelf;
            auto *list = item("historyList");
            auto *cardList = item("historyCards");
            if (!shelf.isValid() || !list || !cardList) return false;
            const int already = cardList->property("count").toInt();
            constexpr int added = 30;
            QStringList folders;
            for (int i = 0; i < added; ++i) {
                const auto title = QString("Series %1").arg(i) + (i % 3 ? "" : " with a title that takes a second line when the window is narrow");
                const QDir folder(shelf.filePath(title));
                const auto file = folder.filePath("Episode 1.mkv");
                if (!folder.mkpath(".") || !QFile(file).open(QIODevice::WriteOnly)) return false;
                folders << QFileInfo(file).canonicalPath();
                history.opened(folders.last() + "/Episode 1.mkv", 12, 0, {}, false, {}, {}, {});
                history.updateProgress(folders.last() + "/Episode 1.mkv", 3, 12);
            }
            const auto savedWindow = window.size();
            const bool reading = QAccessible::isActive();
            QAccessible::setActive(false);
            const auto slotAt = [&](int index) {
                QQuickItem *slot = nullptr;
                QMetaObject::invokeMethod(cardList, "itemAt", Q_RETURN_ARG(QQuickItem *, slot), Q_ARG(int, index));
                return slot;
            };
            const auto count = [&] { return cardList->property("count").toInt(); };
            const auto cardIn = [&](int index) { return slotAt(index)->property("card").value<QQuickItem *>(); };
            const auto loadedCards = [&] {
                int loaded = 0;
                for (int i = 0; i < count(); ++i) loaded += bool(cardIn(i));
                return loaded;
            };
            const auto known = [&] {
                for (int i = 0; i < count(); ++i) if (slotAt(i)->property("guessed").toBool()) return false;
                return count() == already + added;
            };
            const auto places = [&] {
                QList<qreal> found{list->property("contentHeight").toReal()};
                for (int i = 0; i < count(); ++i) found << slotAt(i)->y() << slotAt(i)->height();
                return found;
            };
            const auto scrollTo = [&](qreal y) { list->setProperty("contentY", y); };
            const auto bottom = [&] { return list->property("contentHeight").toReal() - list->height(); };
            // Without a frame in between, so a gap would show even in a fast scroll.
            const auto gap = [&] {
                const qreal top = list->property("contentY").toReal();
                for (int i = 0; i < count(); ++i) {
                    const auto *slot = slotAt(i);
                    if (slot->y() + slot->height() > top && slot->y() < top + list->height() && !cardIn(i)) return i;
                }
                return -1;
            };
            for (const auto size : {QSize(1000, 700), QSize(420, 500)}) {
                window.resize(size);
                scrollTo(0);
                if (!until("History knows every card's height with few of them loaded", [&] { return known() && loadedCards() <= 10; })) {
                    qCritical() << loadedCards() << "loaded of" << count();
                    return false;
                }
                const auto before = places();
                QAccessible::setActive(true);
                if (!until("a screen reader can reach every card", [&] { return loadedCards() == count(); })) return false;
                frame();
                if (places() != before) { qCritical() << "FAIL cards keep their places when they load" << before << places(); return false; }
                qInfo() << "PASS cards keep their places when they load in" << size;
                QAccessible::setActive(false);
                if (!until("cards far from the viewport are unloaded", [&] { return loadedCards() <= 10; })) return false;
                for (const qreal part : {.5, 1., .2, .9, 0., .7}) {
                    scrollTo(bottom() * part);
                    if (const int missing = gap(); missing >= 0) { qCritical() << "FAIL a jump leaves a gap at card" << missing << part; return false; }
                    frame();
                }
                for (qreal y = 0; y < bottom(); y += 97) {
                    scrollTo(y);
                    if (const int missing = gap(); missing >= 0) { qCritical() << "FAIL scrolling leaves a gap at card" << missing << y; return false; }
                }
                qInfo() << "PASS scrolling never leaves a gap in" << size;
            }
            window.resize(1000, 700);
            if (!until("History is wide again", known)) return false;
            {
                // The focus goes through every card in order, loaded or not, and stays on a card that scrolls away.
                auto *hints = QGuiApplication::styleHints();
                const auto tabs = hints->tabFocusBehavior();
                hints->setTabFocusBehavior(Qt::TabFocusAllControls);
                scrollTo(0);
                const auto focused = [&] {
                    for (int i = 0; i < count(); ++i) if (slotAt(i)->isAncestorOf(window.activeFocusItem())) return i;
                    return -1;
                };
                const auto walk = [&](Qt::Key key, int from, int to) {
                    int last = from;
                    for (int presses = 0; last != to && presses < 400; ++presses) {
                        keyPress(key, key == Qt::Key_Backtab ? Qt::ShiftModifier : Qt::NoModifier);
                        const int now = focused();
                        if (now != last && std::abs(now - last) != 1) { qCritical() << "FAIL focus jumps from card" << last << "to" << now; return false; }
                        last = now;
                        if (presses % 10 == 0) processSmokeEvents();
                    }
                    return last == to;
                };
                cardIn(0)->findChild<QQuickItem *>("seeFiles")->forceActiveFocus(Qt::TabFocusReason);
                if (!walk(Qt::Key_Tab, 0, count() - 1) || !walk(Qt::Key_Backtab, count() - 1, 0)) return false;
                qInfo("PASS Tab goes through every card in both directions");
                const int middle = count() / 2;
                scrollTo(slotAt(middle)->y());
                processSmokeEvents();
                auto *files = cardIn(middle)->findChild<QQuickItem *>("seeFiles");
                files->forceActiveFocus(Qt::TabFocusReason);
                scrollTo(0);
                processSmokeEvents();
                frame();
                if (focused() != middle || !files->hasActiveFocus()) { qCritical("FAIL a card keeps the focus when it scrolls away"); return false; }
                qInfo("PASS a card keeps the focus when it scrolls away");
                hints->setTabFocusBehavior(tabs);
            }
            {
                // A folder removed far from the viewport takes away its own height and nothing else.
                const int middle = count() / 2;
                const auto before = places();
                const auto folder = slotAt(middle)->property("group").toMap()["folder"].toString();
                const qreal height = slotAt(middle)->height();
                scrollTo(200);
                history.removeFolder(folder, false);
                if (!until("removing a card that isn't loaded closes its space", [&] {
                    return count() == already + added - 1 && std::abs(before.first() - height - 16 - list->property("contentHeight").toReal()) < 1
                        && list->property("contentY").toReal() == 200;
                })) return false;
                history.undoRemoval();
                if (!until("Undo gives the card its space back", [&] { return known() && places() == before; })) return false;
                // The name of one series, in the middle of the list.
                item("historySearch")->setProperty("text", "Series 17");
                if (!until("searching finds a card that wasn't loaded", [&] { return count() == 1 && cardIn(0); })) return false;
                item("historySearch")->setProperty("text", "");
                if (!until("clearing the search brings every card back in place", [&] {
                    return known() && places() == before && loadedCards() <= 10;
                })) return false;
            }
            for (const auto &folder : folders) history.removeFolder(folder, false);
            window.resize(savedWindow);
            QAccessible::setActive(reading);
            if (!until("History has its own cards again", [&] { return count() == already; })) return false;
        }

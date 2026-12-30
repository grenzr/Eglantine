// SPDX-FileCopyrightText: 2020 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QStringList>
#include <QVariantList>

#include "yuzu/util/qml_dialog.h"

class QTimer;

namespace Common {
class ParamPackage;
}

namespace InputCommon {
class InputSubsystem;
}

namespace Settings {
struct TouchFromButtonMap;
}

class ConfigureTouchFromButton : public QmlDialog {
    Q_OBJECT

    Q_PROPERTY(QStringList mappings READ mappings NOTIFY mappingsChanged)
    Q_PROPERTY(int mappingIndex READ mappingIndex WRITE setMappingIndex NOTIFY mappingsChanged)
    Q_PROPERTY(QVariantList bindings READ bindings NOTIFY bindingsChanged)
    Q_PROPERTY(int currentBinding READ currentBinding WRITE setCurrentBinding NOTIFY
                   bindingsChanged)
    Q_PROPERTY(bool polling READ polling NOTIFY bindingsChanged)
    Q_PROPERTY(int screenWidth READ screenWidth CONSTANT)
    Q_PROPERTY(int screenHeight READ screenHeight CONSTANT)

public:
    explicit ConfigureTouchFromButton(QWidget* parent,
                                      const std::vector<Settings::TouchFromButtonMap>& touch_maps_,
                                      InputCommon::InputSubsystem* input_subsystem_,
                                      int default_index = 0);
    ~ConfigureTouchFromButton() override;

    int GetSelectedIndex() const;
    std::vector<Settings::TouchFromButtonMap> GetMaps() const;

    [[nodiscard]] QStringList mappings() const;
    [[nodiscard]] int mappingIndex() const {
        return selected_index;
    }
    void setMappingIndex(int index);
    [[nodiscard]] QVariantList bindings() const;
    [[nodiscard]] int currentBinding() const {
        return current_binding;
    }
    void setCurrentBinding(int row);
    [[nodiscard]] bool polling() const {
        return input_setter.has_value();
    }
    [[nodiscard]] int screenWidth() const;
    [[nodiscard]] int screenHeight() const;

    Q_INVOKABLE void newMapping();
    Q_INVOKABLE void deleteMapping();
    Q_INVOKABLE void renameMapping();
    Q_INVOKABLE void newBinding(int x, int y);
    Q_INVOKABLE void editBinding(int row);
    Q_INVOKABLE void deleteBinding();
    Q_INVOKABLE void setCoordinates(int row, int x, int y);

public slots:
    void ApplyConfiguration();

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

signals:
    void mappingsChanged();
    void bindingsChanged();

private:
    struct Binding {
        std::string param;
        int x{};
        int y{};
    };

    void LoadBindings();
    void GetButtonInput(int row_index, bool is_new);
    void SetPollingResult(const Common::ParamPackage& params, bool cancel);
    void SaveCurrentMapping();

    std::vector<Settings::TouchFromButtonMap> touch_maps;
    std::vector<Binding> binding_rows;
    InputCommon::InputSubsystem* input_subsystem;
    int selected_index;
    int current_binding{-1};
    int polling_row{-1};

    std::unique_ptr<QTimer> timeout_timer;
    std::unique_ptr<QTimer> poll_timer;
    std::optional<std::function<void(const Common::ParamPackage&, bool)>> input_setter;
};

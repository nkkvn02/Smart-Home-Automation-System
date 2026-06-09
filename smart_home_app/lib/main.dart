import 'dart:async';
import 'dart:convert';

import 'package:flutter/material.dart';
import 'package:flutter_colorpicker/flutter_colorpicker.dart';
import 'package:http/http.dart' as http;

void main() {
  runApp(const SmartHomeApp());
}

class SmartHomeApp extends StatelessWidget {
  const SmartHomeApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Smart Home',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(
        colorSchemeSeed: Colors.teal,
        brightness: Brightness.dark,
        useMaterial3: true,
      ),
      home: const SmartHomePage(),
    );
  }
}

class LightZone {
  final String id;
  final String name;
  bool isOn;
  double brightness;
  Color color;

  LightZone({
    required this.id,
    required this.name,
    this.isOn = false,
    this.brightness = 100,
    this.color = Colors.white,
  });
}

class FanDevice {
  final String id;
  final String name;
  bool isOn;

  FanDevice({
    required this.id,
    required this.name,
    this.isOn = false,
  });
}

class SmartHomePage extends StatefulWidget {
  const SmartHomePage({super.key});

  @override
  State<SmartHomePage> createState() => _SmartHomePageState();
}

class _SmartHomePageState extends State<SmartHomePage> {
  static const String esp32BaseUrl = 'http://192.168.1.12';
  static const String rgbUrl = '$esp32BaseUrl/rgb';
  static const String garageUrl = '$esp32BaseUrl/garage';
  static const String fanUrl = '$esp32BaseUrl/fan';
  static const String stateUrl = '$esp32BaseUrl/state';

  bool garageOpen = false;
  bool garageLoading = false;

  int gasRaw = 0;
  double gasVoltage = 0;
  String gasStatus = 'normal';

  double temperatureC = 0;
  double humidityPercent = 0;
  bool climateOk = false;

  Timer? refreshTimer;

  final List<LightZone> zones = [
    LightZone(id: 'bedroom_1', name: 'Bedroom 1'),
    LightZone(id: 'bedroom_2', name: 'Bedroom 2'),
    LightZone(id: 'living_room', name: 'Living Room'),
    LightZone(id: 'outside', name: 'Outside'),
  ];

  final List<FanDevice> fans = [
    FanDevice(id: 'bedroom_1', name: 'Bedroom 1 Fan'),
    FanDevice(id: 'bedroom_2', name: 'Bedroom 2 Fan'),
  ];

  @override
  void initState() {
    super.initState();
    loadEsp32State();
    refreshTimer = Timer.periodic(
      const Duration(seconds: 2),
      (_) => loadEsp32State(showErrors: false),
    );
  }

  @override
  void dispose() {
    refreshTimer?.cancel();
    super.dispose();
  }

  void showMessage(String message) {
    if (!mounted) return;

    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(content: Text(message)),
    );
  }

  Future<void> loadEsp32State({bool showErrors = true}) async {
    try {
      final response = await http.get(Uri.parse(stateUrl));

      if (response.statusCode != 200) return;

      final data = jsonDecode(response.body);

      setState(() {
        garageOpen = data['garage']?['open'] == true;

        final gas = data['gas'];
        if (gas is Map) {
          gasRaw = gas['raw'] ?? 0;
          gasVoltage = (gas['voltage'] ?? 0).toDouble();
          gasStatus = gas['status'] ?? 'normal';
        }

        final climate = data['climate'];
        if (climate is Map) {
          temperatureC = (climate['temperature'] ?? 0).toDouble();
          humidityPercent = (climate['humidity'] ?? 0).toDouble();
          climateOk = climate['ok'] == true;
        }

        final fanStates = data['fans'];
        if (fanStates is List) {
          for (final fanState in fanStates) {
            for (final fan in fans) {
              if (fan.id == fanState['fan']) {
                fan.isOn = fanState['power'] == true;
              }
            }
          }
        }
      });
    } catch (error) {
      if (showErrors) showMessage('Cannot load ESP32 state');
      debugPrint('State load error: $error');
    }
  }

  Future<void> sendGarageCommand(bool open) async {
    setState(() {
      garageLoading = true;
    });

    try {
      final response = await http.post(
        Uri.parse(garageUrl),
        headers: {'Content-Type': 'application/json'},
        body: jsonEncode({'open': open}),
      );

      if (response.statusCode == 200) {
        setState(() {
          garageOpen = open;
        });

        showMessage(open ? 'Garage opened' : 'Garage closed');
      } else {
        showMessage('Garage error: ${response.statusCode}');
      }
    } catch (error) {
      showMessage('Cannot connect to garage');
    } finally {
      if (mounted) {
        setState(() {
          garageLoading = false;
        });
      }
    }
  }

  Future<void> sendFanCommand(FanDevice fan, bool power) async {
    setState(() {
      fan.isOn = power;
    });

    try {
      final response = await http.post(
        Uri.parse(fanUrl),
        headers: {'Content-Type': 'application/json'},
        body: jsonEncode({
          'fan': fan.id,
          'power': power,
        }),
      );

      if (response.statusCode != 200) {
        setState(() {
          fan.isOn = !power;
        });

        showMessage('Fan error: ${response.statusCode}');
      }
    } catch (error) {
      setState(() {
        fan.isOn = !power;
      });

      showMessage('Cannot connect to fan');
    }
  }

  Future<void> sendLightCommand(LightZone zone) async {
    final command = {
      'zone': zone.id,
      'power': zone.isOn,
      'brightness': zone.brightness.round(),
      'r': zone.color.red,
      'g': zone.color.green,
      'b': zone.color.blue,
    };

    try {
      await http.post(
        Uri.parse(rgbUrl),
        headers: {'Content-Type': 'application/json'},
        body: jsonEncode(command),
      );
    } catch (error) {
      debugPrint('RGB connection error: $error');
    }
  }

  void openColorPicker(LightZone zone) {
    Color selectedColor = zone.color;

    showDialog(
      context: context,
      builder: (context) {
        return AlertDialog(
          title: Text('${zone.name} Color'),
          content: SingleChildScrollView(
            child: ColorPicker(
              pickerColor: selectedColor,
              onColorChanged: (color) {
                selectedColor = color;
              },
              enableAlpha: false,
              displayThumbColor: true,
            ),
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.pop(context),
              child: const Text('Cancel'),
            ),
            FilledButton(
              onPressed: () {
                setState(() {
                  zone.color = selectedColor;
                  zone.isOn = true;
                });

                sendLightCommand(zone);
                Navigator.pop(context);
              },
              child: const Text('Save'),
            ),
          ],
        );
      },
    );
  }

  Color getGasColor() {
    if (gasStatus == 'danger') return Colors.red;
    if (gasStatus == 'warning') return Colors.orange;
    return Colors.green;
  }

  Widget buildClimateCard() {
    return Card(
      margin: const EdgeInsets.only(bottom: 14),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Row(
          children: [
            CircleAvatar(
              backgroundColor: climateOk ? Colors.blue : Colors.grey,
              child: const Icon(Icons.thermostat),
            ),
            const SizedBox(width: 14),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  const Text(
                    'Temperature & Humidity',
                    style: TextStyle(fontSize: 20, fontWeight: FontWeight.w600),
                  ),
                  Text(
                    climateOk
                        ? '${temperatureC.toStringAsFixed(1)} C  |  ${humidityPercent.toStringAsFixed(0)}%'
                        : 'Sensor not ready',
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget buildGasCard() {
    final color = getGasColor();

    return Card(
      margin: const EdgeInsets.only(bottom: 14),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Row(
          children: [
            CircleAvatar(
              backgroundColor: color,
              child: const Icon(Icons.air),
            ),
            const SizedBox(width: 14),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  const Text(
                    'Air Quality',
                    style: TextStyle(fontSize: 20, fontWeight: FontWeight.w600),
                  ),
                  Text(
                    '${gasStatus.toUpperCase()}  |  ${gasVoltage.toStringAsFixed(2)}V  |  Raw $gasRaw',
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget buildGarageCard() {
    return Card(
      margin: const EdgeInsets.only(bottom: 14),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          children: [
            Row(
              children: [
                const Expanded(
                  child: Text(
                    'Garage Door',
                    style: TextStyle(fontSize: 20, fontWeight: FontWeight.w600),
                  ),
                ),
                Text(
                  garageLoading
                      ? 'Moving...'
                      : garageOpen
                          ? 'Open'
                          : 'Closed',
                ),
              ],
            ),
            const SizedBox(height: 14),
            Row(
              children: [
                Expanded(
                  child: FilledButton(
                    onPressed:
                        garageLoading ? null : () => sendGarageCommand(true),
                    child: const Text('Open'),
                  ),
                ),
                const SizedBox(width: 12),
                Expanded(
                  child: FilledButton.tonal(
                    onPressed:
                        garageLoading ? null : () => sendGarageCommand(false),
                    child: const Text('Close'),
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }

  Widget buildFanCard(FanDevice fan) {
    return Card(
      margin: const EdgeInsets.only(bottom: 14),
      child: SwitchListTile(
        title: Text(
          fan.name,
          style: const TextStyle(fontSize: 20, fontWeight: FontWeight.w600),
        ),
        value: fan.isOn,
        onChanged: (value) {
          sendFanCommand(fan, value);
        },
      ),
    );
  }

  Widget buildLightCard(LightZone zone) {
    final previewColor = zone.isOn ? zone.color : Colors.grey.shade700;

    return Card(
      margin: const EdgeInsets.only(bottom: 14),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          children: [
            Row(
              children: [
                CircleAvatar(backgroundColor: previewColor),
                const SizedBox(width: 12),
                Expanded(
                  child: Text(
                    zone.name,
                    style: const TextStyle(fontSize: 20, fontWeight: FontWeight.w600),
                  ),
                ),
                Switch(
                  value: zone.isOn,
                  onChanged: (value) {
                    setState(() {
                      zone.isOn = value;
                    });

                    sendLightCommand(zone);
                  },
                ),
              ],
            ),
            const SizedBox(height: 12),
            Text('Brightness: ${zone.brightness.round()}%'),
            Slider(
              value: zone.brightness,
              min: 0,
              max: 100,
              divisions: 100,
              label: '${zone.brightness.round()}%',
              onChanged: zone.isOn
                  ? (value) {
                      setState(() {
                        zone.brightness = value;
                      });
                    }
                  : null,
              onChangeEnd: (_) {
                sendLightCommand(zone);
              },
            ),
            SizedBox(
              width: double.infinity,
              child: FilledButton(
                onPressed: zone.isOn ? () => openColorPicker(zone) : null,
                child: const Text('Choose Color'),
              ),
            ),
          ],
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('Smart Home Controller'),
        actions: [
          IconButton(
            onPressed: loadEsp32State,
            icon: const Icon(Icons.refresh),
          ),
        ],
      ),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          buildClimateCard(),
          buildGasCard(),
          buildGarageCard(),
          ...fans.map(buildFanCard),
          ...zones.map(buildLightCard),
        ],
      ),
    );
  }
}
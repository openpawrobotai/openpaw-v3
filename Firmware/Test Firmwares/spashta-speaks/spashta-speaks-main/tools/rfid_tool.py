import sys
import serial
import serial.tools.list_ports
import nfc
from PyQt5.QtWidgets import (
    QApplication, QWidget, QVBoxLayout, QPushButton, 
    QLabel, QComboBox, QMessageBox
)
from PyQt5.QtWidgets import QInputDialog
from PyQt5.QtGui import QColor
from PyQt5.QtCore import Qt

# Configuration (change as needed)
SECTOR = 4
BLOCK = 1  # Define the exact block within sector 4
KEY_A = b"\xD3\xF7\xD3\xF7\xD3\xF7"  # Changeable in script

class NFCWriterApp(QWidget):
    def __init__(self):
        super().__init__()
        self.serial_port = None
        self.reader = None
        self.initUI()

    def initUI(self):
        self.setWindowTitle("Zippy RFID writer")
        self.setGeometry(100, 100, 300, 200)

        layout = QVBoxLayout()

        self.port_label = QLabel("Select USB Port:")
        layout.addWidget(self.port_label)

        self.connect_btn = QPushButton("Connect")
        self.connect_btn.setEnabled(False)
        self.connect_btn.clicked.connect(self.connect_device)
        layout.addWidget(self.connect_btn)
        
        self.port_combo = QComboBox()
        self.refresh_ports()
        layout.addWidget(self.port_combo)

        self.status_label = QLabel("Status: Not Connected")
        layout.addWidget(self.status_label)

        self.write_btn = QPushButton("Write Number to Card")
        self.write_btn.setEnabled(False)
        self.write_btn.clicked.connect(self.write_number)
        layout.addWidget(self.write_btn)

        self.setLayout(layout)
        self.port_combo.currentIndexChanged.connect(self.enable_connect_button)
        self.setWindowTitle("Zippy RFID writer")

    def refresh_ports(self):
        self.port_combo.clear()
        ports = serial.tools.list_ports.comports()
        for port in ports:
            self.port_combo.addItem(port.device)
        if ports:
            self.connect_btn.setEnabled(True)
        else:
            self.connect_btn.setEnabled(False)

    def enable_connect_button(self):
        self.connect_btn.setEnabled(bool(self.port_combo.currentText()))

    def connect_device(self):
        port = self.port_combo.currentText()
        try:
            self.serial_port = serial.Serial(port, 115200, timeout=1)
            if self.is_nfc_reader():
                self.status_label.setText("Connected ✅")
                self.status_label.setStyleSheet("color: green;")
                self.write_btn.setEnabled(True)
            else:
                self.serial_port.close()
                QMessageBox.critical(self, "Error", "Not an NFC Reader. Try another device.")
                self.refresh_ports()
        except serial.SerialException as e:
            QMessageBox.critical(self, "Error", f"Failed to connect: {str(e)}")

    def is_nfc_reader(self):
        """ Check if the connected USB device is an NFC reader """
        try:
            clf = nfc.ContactlessFrontend()
            if clf.open("usb"):
                self.reader = clf
                return True
        except Exception:
            return False
        return False

    def write_number(self):
        number, ok = self.get_number_input()
        if not ok:
            return  # Exit if user cancels the input

        QMessageBox.information(self, "Info", "Place the card on the reader.")
        if self.reader:
            success = self.write_to_card(number)
            if success:
                QMessageBox.information(self, "Success", "Number written successfully!")
                self.status_label.setText("Validation successful ✅")
                self.status_label.setStyleSheet("color: blue;")
            else:
                QMessageBox.critical(self, "Error", "Failed to write the number.")

    def get_number_input(self):
        """ Get a number input from the user via a dialog """
        number, ok = QInputDialog.getInt(self, "Enter Number", "Enter a number to write to the NFC card:", min=0, max=999999)
        return number, ok

    def write_to_card(self, number):
        """ Write a number to the NFC card and validate """
        try:
            tag = self.reader.connect(rdwr={'on-connect': lambda tag: False})
            if not tag:
                return False

            data = number.to_bytes(4, 'big')  # Convert number to 4-byte representation
            print("WRITE data = {}".format(data))
            sector_offset = SECTOR * 4 + BLOCK  # Calculate the block in absolute memory

            tag.auth(sector_offset, key=KEY_A, key_type='A')  # Authenticate
            tag.write(sector_offset, data)  # Write number

            # Read back to validate
            read_data = tag.read(sector_offset)
            print("READ data = {}".format(read_data[:4]))
            return read_data[:4] == data

        except Exception as e:
            print(f"Write failed: {e}")
            return False

if __name__ == "__main__":
    app = QApplication(sys.argv)
    window = NFCWriterApp()
    window.show()
    sys.exit(app.exec_())

import csv
import io
import json
import urllib.request
from pathlib import Path

URL = 'https://davidmegginson.github.io/ourairports-data/airports.csv'
out = Path(__file__).resolve().parent.parent / 'src' / 'pkjs' / 'airports.json'
codes, latitudes, longitudes = [], [], []
with urllib.request.urlopen(URL) as response:
    for airport in csv.DictReader(io.TextIOWrapper(response, encoding='utf-8')):
        if (airport['type'] in ('large_airport', 'medium_airport') and airport['scheduled_service'] == 'yes'
                and len(airport['iata_code']) == 3):
            codes.append(airport['iata_code'])
            latitudes.append(round(float(airport['latitude_deg']) * 100))
            longitudes.append(round(float(airport['longitude_deg']) * 100))
airports = {'codes': ''.join(codes), 'latitudes': latitudes, 'longitudes': longitudes}
out.write_text(json.dumps(airports, separators=(',', ':')) + '\n', encoding='utf-8')
print(len(codes), 'airports,', out.stat().st_size, 'bytes')
